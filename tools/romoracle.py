"""Run VIC-20 BASIC ROM float routines in py65, as a test oracle.

The ROM images are read from orig/rom/ (copied from VICE's data files) and
are never committed.
"""
import os

from py65.devices.mpu6502 import MPU

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASIC_ROM = os.path.join(ROOT, "orig", "rom", "basic-901486-01.bin")
KERNAL_ROM = os.path.join(ROOT, "orig", "rom", "kernal.901486-06.bin")

SENTINEL = 0x02FF          # return address target (RTS lands on $0300)
ERROR_ENTRY = 0xC437       # BASIC error handler; X = error number
MEM_OPERAND = 0x0340       # where packed operands are placed

ENTRY = {
    "FADD": 0xD867, "FSUB": 0xD850, "FMULT": 0xDA28, "FDIV": 0xDB0F,
    "FCOMP": 0xDC5B, "INT": 0xDCCC, "QINT": 0xDC9B, "MOVMF": 0xDBD4,
    "RND": 0xE0BB, "FADDT": 0xD86A, "FSUBT": 0xD853, "FMULTT": 0xDA2B,
    "FDIVT": 0xDB12, "GIVAYF": 0xD391,
}
OPS = list(ENTRY)          # same order as the C shim's enum
# entry points that expect A = FACEXP with the Z flag set accordingly
NEEDS_FACEXP_IN_A = {"FADDT", "FMULTT", "FDIVT"}


class RomOracle:
    def __init__(self):
        self.mpu = MPU()
        m = self.mpu.memory
        basic = open(BASIC_ROM, "rb").read()
        kernal = open(KERNAL_ROM, "rb").read()
        for i, b in enumerate(basic):
            m[0xC000 + i] = b
        for i, b in enumerate(kernal):
            m[0xE000 + i] = b

    def call(self, name, zp, mem=None, a=0, y=0, max_steps=200000):
        """Run routine `name` with zero page `zp` (256 bytes).

        Returns (zp_after, mem_after, a_reg, error_code)."""
        mpu, m = self.mpu, self.mpu.memory
        for i in range(256):
            m[i] = zp[i]
        if mem is not None:
            for i in range(5):
                m[MEM_OPERAND + i] = mem[i]
        mpu.sp = 0xFF
        # push return address SENTINEL (RTS adds 1)
        m[0x1FF] = SENTINEL >> 8
        m[0x1FE] = SENTINEL & 0xFF
        mpu.sp = 0xFD
        mpu.a, mpu.x, mpu.y = a, 0, y
        mpu.p = 0x20
        if name in ("FADD", "FSUB", "FMULT", "FDIV", "FCOMP"):
            mpu.a, mpu.y = MEM_OPERAND & 0xFF, MEM_OPERAND >> 8
        elif name == "MOVMF":
            mpu.x, mpu.y = MEM_OPERAND & 0xFF, MEM_OPERAND >> 8
        elif name in NEEDS_FACEXP_IN_A:
            mpu.a = zp[0x61]
            mpu.p = 0x20 | (0x02 if mpu.a == 0 else 0) | (0x80 if mpu.a & 0x80 else 0)
        mpu.pc = ENTRY[name]
        err = 0
        for _ in range(max_steps):
            if mpu.pc == SENTINEL + 1:
                break
            if mpu.pc == ERROR_ENTRY:
                err = mpu.x
                break
            mpu.step()
        else:
            raise RuntimeError(f"{name} did not return")
        return bytes(m[0:256]), bytes(m[MEM_OPERAND:MEM_OPERAND + 5]), mpu.a, err


CHRGET_TEMPLATE = 0xE387   # 24 bytes copied to $0073 by BASIC init
TEXT_ADDR = 0x0200
STUB_ADDR = 0x0380


def fin(oracle, text):
    """Parse a numeric literal with the ROM's FIN; return the FAC state as
    (exp, m0, m1, m2, m3, sign, rounding byte)."""
    m = oracle.mpu.memory
    for i in range(24):
        m[0x73 + i] = m[CHRGET_TEMPLATE + i]
    data = text.encode("ascii") + b"\x00"
    for i, b in enumerate(data):
        m[TEXT_ADDR + i] = b
    ptr = TEXT_ADDR - 1                       # CHRGET pre-increments
    # stub: JSR $0073 (CHRGET) ; JSR $DCF3 (FIN) ; RTS
    stub = [0x20, 0x73, 0x00, 0x20, 0xF3, 0xDC, 0x60]
    for i, b in enumerate(stub):
        m[STUB_ADDR + i] = b
    zp = bytearray(m[0:256])
    zp[0x7A], zp[0x7B] = ptr & 0xFF, ptr >> 8
    for a in range(0x5D, 0x71):
        zp[a] = 0
    saved = ENTRY.get("_STUB")
    ENTRY["_STUB"] = STUB_ADDR
    try:
        z, _, _, err = oracle.call("_STUB", zp)
    finally:
        if saved is None:
            del ENTRY["_STUB"]
    if err:
        raise ValueError(f"FIN error {err} for {text!r}")
    return tuple(z[0x61:0x67]) + (z[0x70],)
