"""Minimal client for the VICE binary monitor protocol (API v2, VICE 3.5+).

Starts xvic headless (under Xvfb), talks to it over TCP, and exposes the few
operations the test harness needs: memory get/set, checkpoints, keyboard feed,
resume, reset and quit.
"""
import os
import shutil
import socket
import struct
import subprocess
import time

STX = 0x02
API = 0x02

CMD_MEM_GET = 0x01
CMD_MEM_SET = 0x02
CMD_CHECKPOINT_SET = 0x12   # answered with a 0x11 checkpoint-info response
CMD_CHECKPOINT_DELETE = 0x13
CMD_REGISTERS_GET = 0x31
CMD_KEYBOARD_FEED = 0x72
CMD_PING = 0x81
CMD_EXIT = 0xAA
CMD_QUIT = 0xBB
CMD_RESET = 0xCC
CMD_AUTOSTART = 0xDD

RESP_CHECKPOINT_INFO = 0x11
RESP_STOPPED = 0x62
RESP_RESUMED = 0x63
RESP_JAM = 0x61

OP_LOAD, OP_STORE, OP_EXEC = 1, 2, 4


class ViceError(Exception):
    pass


class Vice:
    def __init__(self, port=6502, extra_args=(), warp=True, xvic="xvic", log=None):
        self.port = port
        self.req_id = 0
        self.pending = []          # unsolicited events received while waiting
        args = [
            xvic, "-default", "-model", "vic20ntsc", "-memory", "8k",
            "-sounddev", "dummy", "+confirmonexit",
            "-binarymonitor", "-binarymonitoraddress", f"ip4://127.0.0.1:{port}",
            "+drive8truedrive", "-virtualdev8",
        ]
        if warp:
            args.append("-warp")
        args += list(extra_args)
        if not os.environ.get("DISPLAY") and shutil.which("xvfb-run"):
            args = ["xvfb-run", "-a"] + args
        self.log = open(log or os.devnull, "w")
        self.proc = subprocess.Popen(args, stdout=self.log, stderr=subprocess.STDOUT)
        self.sock = self._connect()

    # ---- transport -------------------------------------------------------
    def _connect(self, timeout=30.0):
        t0 = time.time()
        while time.time() - t0 < timeout:
            if self.proc.poll() is not None:
                raise ViceError(f"xvic exited with code {self.proc.returncode}")
            try:
                s = socket.create_connection(("127.0.0.1", self.port), timeout=1)
                s.settimeout(None)
                return s
            except OSError:
                time.sleep(0.2)
        raise ViceError("could not connect to the VICE binary monitor")

    def _recv_exact(self, n):
        buf = b""
        while len(buf) < n:
            chunk = self.sock.recv(n - len(buf))
            if not chunk:
                raise ViceError("monitor connection closed")
            buf += chunk
        return buf

    def _read_response(self):
        hdr = self._recv_exact(12)
        stx, api, length, rtype, err, rid = struct.unpack("<BBIBBI", hdr)
        if stx != STX:
            raise ViceError(f"bad response header {hdr!r}")
        body = self._recv_exact(length)
        return rtype, err, rid, body

    def command(self, cmd, body=b""):
        """Send a command and return its body; queue unrelated events."""
        self.req_id += 1
        rid = self.req_id
        self.sock.sendall(struct.pack("<BBIIB", STX, API, len(body), rid, cmd) + body)
        while True:
            rtype, err, r, rbody = self._read_response()
            if r == rid:
                if err:
                    raise ViceError(f"command {cmd:#x} failed with error {err:#x}")
                return rbody
            self.pending.append((rtype, err, r, rbody))

    def wait_event(self, types, timeout=None):
        """Wait for an unsolicited event of one of `types`; return (type, body)."""
        for i, ev in enumerate(self.pending):
            if ev[0] in types:
                del self.pending[i]
                return ev[0], ev[3]
        self.sock.settimeout(timeout)
        try:
            while True:
                rtype, err, r, body = self._read_response()
                if rtype in types:
                    return rtype, body
        finally:
            self.sock.settimeout(None)

    # ---- operations ------------------------------------------------------
    def mem_get(self, start, end, side_effects=False):
        body = struct.pack("<BHHBH", int(side_effects), start, end, 0, 0)
        r = self.command(CMD_MEM_GET, body)
        n = struct.unpack_from("<H", r)[0]
        return r[2:2 + n]

    def mem_set(self, start, data, side_effects=False):
        body = struct.pack("<BHHBH", int(side_effects), start, start + len(data) - 1, 0, 0) + bytes(data)
        self.command(CMD_MEM_SET, body)

    def peek(self, addr):
        return self.mem_get(addr, addr)[0]

    def peek16(self, addr):
        b = self.mem_get(addr, addr + 1)
        return b[0] | b[1] << 8

    def checkpoint(self, start, end=None, op=OP_EXEC, stop=True, temporary=False):
        body = struct.pack("<HHBBBB", start, start if end is None else end,
                           int(stop), 1, op, int(temporary))
        r = self.command(CMD_CHECKPOINT_SET, body)
        return struct.unpack_from("<I", r)[0]

    def delete_checkpoint(self, cp_id):
        self.command(CMD_CHECKPOINT_DELETE, struct.pack("<I", cp_id))

    def registers(self):
        r = self.command(CMD_REGISTERS_GET, b"\x00")
        n = struct.unpack_from("<H", r)[0]
        regs, off = {}, 2
        for _ in range(n):
            size, rid, val = struct.unpack_from("<BBH", r, off)
            regs[rid] = val
            off += size + 1
        return regs

    def keyboard(self, text):
        """Feed PETSCII text into the KERNAL keyboard buffer."""
        data = text.encode("latin1") if isinstance(text, str) else bytes(text)
        self.command(CMD_KEYBOARD_FEED, bytes([len(data)]) + data)

    def autostart(self, path, run=True, index=0):
        name = os.path.abspath(path).encode()
        self.command(CMD_AUTOSTART, struct.pack("<BHB", int(run), index, len(name)) + name)

    def resume(self):
        self.command(CMD_EXIT)

    def run_until_checkpoint(self, timeout=120):
        """Resume and block until a stopping checkpoint fires."""
        self.resume()
        rtype, body = self.wait_event({RESP_CHECKPOINT_INFO, RESP_JAM}, timeout)
        if rtype == RESP_JAM:
            raise ViceError("CPU JAM")
        cp_id, = struct.unpack_from("<I", body)
        # the STOPPED event follows; drain it
        self.wait_event({RESP_STOPPED}, timeout)
        return cp_id

    def reset(self, hard=True):
        self.command(CMD_RESET, bytes([1 if hard else 0]))

    def close(self):
        try:
            self.command(CMD_QUIT)
        except Exception:
            pass
        try:
            self.sock.close()
        except Exception:
            pass
        try:
            self.proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
        self.log.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()
