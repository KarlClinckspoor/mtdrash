"""Profile the original DRASH2 BASIC program, running on the real VIC-20 ROMs
in py65, and record how many CPU cycles each BASIC line takes.

No interrupts are simulated: the numbers are pure interpreter time (the
interrupt's own cost is measured separately). Keys are supplied one per GET
statement by a key function, like the VICE and C test runners.

Records, for each executed line segment (from one change of CURLIN to the
next): line number, cycles, characters printed, and cycles spent in string
garbage collection.
"""
import os
import sys

from py65.devices.mpu6502 import MPU

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from extract_data import d64_files  # noqa: E402
from stmt_map import program_lines, stmt_starts, stmt_index  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASIC_ROM = os.path.join(ROOT, "orig", "rom", "basic-901486-01.bin")
KERNAL_ROM = os.path.join(ROOT, "orig", "rom", "kernal.901486-06.bin")

GONE3 = 0xC7ED             # statement dispatch: A = token, TXTPTR at the statement
GET_HANDLER = 0xCB7B
CHROUT = 0xFFD2
GARBAG = 0xD526            # string garbage collection (C64 $B526)
CURLIN = 0x39


class BasicProfiler:
    def __init__(self, d64):
        self.mpu = MPU()
        m = self.mpu.memory
        for i, b in enumerate(open(BASIC_ROM, "rb").read()):
            m[0xC000 + i] = b
        for i, b in enumerate(open(KERNAL_ROM, "rb").read()):
            m[0xE000 + i] = b
        files = d64_files(d64)
        self.drash1 = files["DRASH1"]
        self.drash2 = files["DRASH2"]
        # text address -> (line, statement index)
        self.stmt_at = {}
        self.line_addr = {}
        for ln, addr, body in program_lines(self.drash2):
            self.line_addr[ln] = addr
            starts = stmt_starts(body)
            for off in range(len(body) + 1):
                self.stmt_at[addr + off] = (ln, stmt_index(starts, off))

    def _run_until(self, pc_target, max_steps):
        mpu = self.mpu
        for _ in range(max_steps):
            if mpu.pc == pc_target:
                return True
            mpu.step()
        return False

    def boot(self):
        """KERNAL + BASIC cold start, then load the game and type RUN."""
        mpu, m = self.mpu, self.mpu.memory
        # keyboard matrix reads as "no key"
        m[0x9121] = 0xFF
        mpu.pc = m[0xFFFC] | m[0xFFFD] << 8
        mpu.sp = 0xFF
        # run until BASIC waits for keyboard input (GETIN loop polls $C6)
        for _ in range(3_000_000):
            mpu.step()
            m[0x9121] = 0xFF
        # load DRASH1 and DRASH2 as the boot loader does
        for i, b in enumerate(self.drash1[2:]):
            m[0x3400 + i] = b
        prg = self.drash2
        base = prg[0] | prg[1] << 8
        for i, b in enumerate(prg[2:]):
            m[base + i] = b
        end = base + len(prg) - 2
        for zp in (0x2D, 0x2F, 0x31):              # VARTAB, ARYTAB, STREND
            m[zp], m[zp + 1] = end & 0xFF, end >> 8
        for zp in (0x33, 0x37):                    # FRETOP, MEMSIZ = $3400
            m[zp], m[zp + 1] = 0x00, 0x34
        m[0x2B], m[0x2C] = base & 0xFF, base >> 8
        m[650] = 128                               # loader: POKE650,128
        for i, ch in enumerate(b"RUN\r"):
            m[0x0277 + i] = ch
        m[0xC6] = 4

    def run(self, keyfn, max_gets, max_cycles=2_000_000_000, on_get=None):
        """Run the game. keyfn(n, profiler) -> PETSCII or -1, for GET number n.

        Returns statement records: (line, stmt, cycles, chars, gc_cycles,
        char_classes), one per statement dispatch, where cycles run from this
        dispatch to the next one. char_classes counts printed characters as
        (printable, cursor-right, cursor-down, other)."""
        mpu, m = self.mpu, self.mpu.memory
        recs = []
        cur = None
        seg_start = mpu.processorCycles
        cls = [0, 0, 0, 0]
        gc_cycles = 0
        gc_ret = None
        gc_start = 0
        n_get = 0
        self.keys_used = []
        start = mpu.processorCycles
        stmt_at = self.stmt_at
        while mpu.processorCycles - start < max_cycles:
            pc = mpu.pc
            if pc == GONE3:
                now = mpu.processorCycles
                if cur is not None:
                    recs.append((cur[0], cur[1], now - seg_start, sum(cls), gc_cycles, tuple(cls)))
                cur = stmt_at.get(m[0x7A] | m[0x7B] << 8, (-1, 0))
                seg_start = now
                cls = [0, 0, 0, 0]
                gc_cycles = 0
            elif pc == GET_HANDLER:
                line = m[CURLIN] | m[CURLIN + 1] << 8
                if line in (30000, 51050):
                    if on_get:
                        on_get(n_get, self)
                    if n_get >= max_gets:
                        break
                    k = keyfn(n_get, self)
                    self.keys_used.append(k)
                    if k < 0:
                        m[0xC6] = 0
                    else:
                        m[0x0277] = k
                        m[0xC6] = 1
                    n_get += 1
            elif pc == CHROUT:
                c = mpu.a
                if 0x20 <= c < 0x80 or c >= 0xA0:
                    cls[0] += 1
                elif c == 0x1D:
                    cls[1] += 1
                elif c == 0x11:
                    cls[2] += 1
                else:
                    cls[3] += 1
            elif pc == GARBAG and gc_ret is None:
                sp = mpu.sp
                gc_ret = ((m[0x100 + ((sp + 1) & 0xFF)] | m[0x100 + ((sp + 2) & 0xFF)] << 8) + 1) & 0xFFFF
                gc_start = mpu.processorCycles
            elif gc_ret is not None and pc == gc_ret:
                gc_cycles += mpu.processorCycles - gc_start
                gc_ret = None
            mpu.step()
        return recs

    # helpers for key functions
    def peek(self, a):
        return self.mpu.memory[a]

    def peek16(self, a):
        return self.mpu.memory[a] | self.mpu.memory[a + 1] << 8

    def mem(self, a, b):
        return bytes(self.mpu.memory[a:b + 1])
