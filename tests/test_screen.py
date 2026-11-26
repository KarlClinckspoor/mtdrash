"""Fuzz the C screen editor model against the VIC-20 KERNAL running in py65.

Usage: python3 tests/test_screen.py [N_SEQUENCES] [SEED]
Builds build/libscreen.so if needed. Exits non-zero on any mismatch.

The ROM side: low memory zeroed (as RAMTAS leaves it), HIBASE $0288 = $10
(8K expansion: screen $1000, colour RAM $9400), CINT ($E518), then each
byte goes through the screen print routine ($E742, where CHROUT goes for
device 3). The keyboard column port $9121 reads $FF (no key), so the scroll
routine's CTRL check sees nothing pressed. After every sequence the screen,
colour RAM (low nibble), the editor's variables and $9005 are compared, and
memory just outside screen and colour RAM is checked to be untouched.
Sequences run in episodes from the READY state, so later sequences start
from screens with scrolled, wrapped and linked lines.
"""
import ctypes
import os
import random
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from romoracle import RomOracle  # noqa: E402

LIB = os.path.join(ROOT, "build", "libscreen.so")
SRC = [os.path.join(ROOT, "src", "core", "screen.c"), os.path.join(ROOT, "tests", "screen_shim.c")]
DEPS = SRC + [os.path.join(ROOT, "src", "core", "screen.h")]

CINT, PRINT = 0xE518, 0xE742
SENTINEL = 0x02FF
SCR, COL, SIZE = 0x1000, 0x9400, 506
# editor variables compared after each sequence
CHECK_LO = ([0x99, 0x9A, 0xC6, 0xC7, 0xC9, 0xCC, 0xCD, 0xCF] + list(range(0xAC, 0xB0))
            + list(range(0xD0, 0xF5)) + list(range(0x286, 0x293)))
# memory around screen/colour RAM that must stay untouched
GUARD = (list(range(0x0F00, 0x1000)) + list(range(SCR + SIZE, 0x1300))
         + list(range(0x9300, 0x9400)))
# Not guarded: $95FA-$97FF (colour RAM past the visible area), which DEL at
# column 0 can write through the stale colour pointer $F3/$F4. The model
# drops those writes; nothing reads them back.
GUARD_BYTE = 0xA5
NAMES = {0xC7: "RVS", 0xD3: "PNTR", 0xD4: "QTSW", 0xD5: "LNMX", 0xD6: "TBLX", 0xD8: "INSRT",
         0x286: "COLOR", 0x292: "AUTODN"}


def build():
    os.makedirs(os.path.dirname(LIB), exist_ok=True)
    if not os.path.exists(LIB) or any(os.path.getmtime(s) > os.path.getmtime(LIB) for s in DEPS):
        subprocess.check_call(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-shared", "-fPIC",
                               "-o", LIB] + SRC)
    lib = ctypes.CDLL(LIB)
    lib.shim_size.restype = ctypes.c_int
    lib.shim_init.argtypes = [ctypes.c_void_p]
    lib.shim_write.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
    lib.shim_poke.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
    lib.shim_dump.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.shim_dump.restype = ctypes.c_int
    return lib


class CScreen:
    def __init__(self, lib):
        self.lib = lib
        self.buf = ctypes.create_string_buffer(lib.shim_size())
        self.out = ctypes.create_string_buffer(0x300 + 2 * SIZE + 1)

    def reset(self):
        self.lib.shim_init(self.buf)

    def poke(self, addr, v):
        self.lib.shim_poke(self.buf, addr, v)

    def write(self, data):
        self.lib.shim_write(self.buf, bytes(data), len(data))

    def dump(self):
        stray = self.lib.shim_dump(self.buf, self.out)
        raw = self.out.raw
        lo = raw[:0x300]
        return ({a: lo[a] for a in CHECK_LO}, raw[0x300:0x300 + SIZE],
                raw[0x300 + SIZE:0x300 + 2 * SIZE], raw[0x300 + 2 * SIZE], stray)


class RomScreen:
    def __init__(self):
        self.mpu = RomOracle().mpu
        self.m = self.mpu.memory

    def call(self, pc, a=0, max_steps=2000000):
        mpu, m = self.mpu, self.m
        m[0x1FF], m[0x1FE] = SENTINEL >> 8, SENTINEL & 0xFF
        mpu.sp, mpu.a, mpu.x, mpu.y, mpu.p = 0xFD, a, 0, 0, 0x24
        mpu.pc = pc
        stop = SENTINEL + 1
        for _ in range(max_steps):
            if mpu.pc == stop:
                return
            mpu.step()
        raise RuntimeError(f"${pc:04X} did not return")

    def reset(self):
        m = self.m
        for a in range(0x300):
            m[a] = 0
        for a in GUARD:
            m[a] = GUARD_BYTE
        m[0x288] = 0x10
        m[0x9121] = 0xFF                    # keyboard columns: no key
        self.call(CINT)

    def poke(self, addr, v):
        self.m[addr] = v

    def write(self, data):
        for b in data:
            self.call(PRINT, b)

    def dump(self):
        m = self.m
        bad_guard = sum(1 for a in GUARD if m[a] != GUARD_BYTE) + (m[0x9121] != 0xFF)
        return ({a: m[a] for a in CHECK_LO}, bytes(m[SCR:SCR + SIZE]),
                bytes(v & 0x0F for v in m[COL:COL + SIZE]), m[0x9005], bad_guard)


# ---- sequence generators ---------------------------------------------------

CURSOR = [0x11, 0x91, 0x1D, 0x9D]
COLOURS = [0x05, 0x1C, 0x1E, 0x1F, 0x9C, 0x9E, 0x9F, 0x90, 0x81] + list(range(0x95, 0x9C))
PRINTABLE = list(range(0x20, 0x60))
GRAPHICS = list(range(0xA0, 0xC0)) + list(range(0xC0, 0xE0))
RARE = [0x14, 0x94, 0x0E, 0x8E, 0x08, 0x09, 0x60, 0x7F, 0xE0, 0xFF, 0x00, 0x80]


def tok(r):
    k = r.random()
    if k < 0.40:
        return r.choice(PRINTABLE)
    if k < 0.55:
        return r.choice(GRAPHICS)
    if k < 0.70:
        return r.choice(CURSOR)
    if k < 0.77:
        return r.choice(COLOURS)
    if k < 0.82:
        return r.choice([0x12, 0x92])
    if k < 0.87:
        return r.choice([0x0D, 0x8D])
    if k < 0.90:
        return 0x22
    if k < 0.93:
        return r.choice([0x13, 0x13, 0x93])
    if k < 0.97:
        return r.choice(RARE)
    return r.randint(0, 255)


def text(r, n):
    out = []
    for _ in range(n):
        k = r.random()
        if k < 0.70:
            out.append(r.choice(PRINTABLE))
        elif k < 0.90:
            out.append(r.choice(GRAPHICS))
        elif k < 0.96:
            out.append(r.choice(COLOURS + [0x12, 0x92]))
        else:
            out.append(0x22)
    return out


def g_mixed(r):
    return [], [tok(r) for _ in range(r.randint(1, 60))]


def g_position(r):
    seq = [0x13] + [0x11] * r.randint(0, 23) + [0x1D] * r.randint(0, 21)
    if r.random() < 0.3:
        seq = [0x13] + [0x1D] * r.randint(0, 21) + [0x11] * r.randint(0, 23)
    if r.random() < 0.3:
        seq.insert(1, r.choice([0x12, 0x92] + COLOURS))
    seq += text(r, r.randint(1, 50))
    if r.random() < 0.5:
        seq.append(r.choice([0x0D, 0x8D]))
    return [], seq


def g_longtext(r):
    seq = text(r, r.randint(20, 120))
    if r.random() < 0.6:
        seq.append(r.choice([0x0D, 0x8D]))
    return [], seq


def g_quote(r):
    seq = [0x22] + [r.choice(CURSOR + COLOURS + [0x12, 0x92, 0x13, 0x93, 0x14, 0x94, 0x0D, 0x8D,
                                                  r.randint(0, 0x1F), r.randint(0x80, 0x9F)]
                             + PRINTABLE[:8]) for _ in range(r.randint(1, 20))]
    if r.random() < 0.7:
        seq.append(0x22)
    return [], seq


def g_insdel(r):
    seq = []
    for _ in range(r.randint(1, 40)):
        k = r.random()
        if k < 0.25:
            seq.append(0x94)
        elif k < 0.45:
            seq.append(0x14)
        elif k < 0.65:
            seq.append(r.choice(CURSOR))
        else:
            seq.append(r.choice(PRINTABLE + GRAPHICS + [0x22, 0x0D, 0x12, 0x92]))
    return [], seq


def g_random(r):
    return [], [r.randint(0, 255) for _ in range(r.randint(1, 40))]


def g_bottom(r):
    """Fill from the bottom rows so output wraps and scrolls."""
    seq = [0x13] + [0x11] * r.randint(18, 23) + [0x1D] * r.randint(0, 21)
    seq += text(r, r.randint(10, 100))
    seq += [tok(r) for _ in range(r.randint(0, 10))]
    return [], seq


def g_poke(r):
    pokes = []
    for _ in range(r.randint(1, 30)):
        off = r.randint(0, SIZE - 1)
        if r.random() < 0.6:
            pokes.append((SCR + off, r.choice([0x20, r.randint(0, 255)])))
        else:
            pokes.append((COL + off, r.randint(0, 15)))
    _, seq = r.choice([g_mixed, g_position, g_insdel])(r)
    return pokes, seq


GENS = [(g_mixed, 25), (g_position, 20), (g_longtext, 12), (g_quote, 8), (g_insdel, 10),
        (g_random, 5), (g_bottom, 12), (g_poke, 8)]


def episode_start(r):
    """Low-memory pokes applied after a reset, to vary editor state."""
    pokes = []
    if r.random() < 0.10:
        pokes.append((0x292, r.randint(1, 255)))      # typing: wrap inserts rows
    if r.random() < 0.15:
        pokes.append((0xC9, r.randint(0, 255)))
    if r.random() < 0.10:
        pokes.append((0x286, r.choice([r.randint(0, 15), r.randint(0, 255)])))
    return pokes


def describe(seq):
    return " ".join(f"{b:02X}" for b in seq)


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 5000
    seed = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    r = random.Random(seed)
    lib = build()
    c, rom = CScreen(lib), RomScreen()
    gens, weights = zip(*GENS)
    counts = {g.__name__[2:]: [0, 0] for g in gens}
    history = []
    bad = 0
    for i in range(n):
        if i == 0 or r.random() < 0.12:
            history = []
            c.reset()
            rom.reset()
            for a, v in episode_start(r):
                c.poke(a, v)
                rom.poke(a, v)
                history.append(("poke", a, v))
        g = r.choices(gens, weights)[0]
        pokes, seq = g(r)
        for a, v in pokes:
            c.poke(a, v)
            rom.poke(a, v)
        c.write(seq)
        rom.write(seq)
        history.append((g.__name__, pokes, seq))
        clo, cscr, ccol, cvic, stray = c.dump()
        rlo, rscr, rcol, rvic, guard = rom.dump()
        ok = clo == rlo and cscr == rscr and ccol == rcol and cvic == rvic and not stray and not guard
        cnt = counts[g.__name__[2:]]
        cnt[0] += 1
        if not ok:
            cnt[1] += 1
            bad += 1
            if bad <= 3:
                print(f"mismatch at sequence {i} ({g.__name__}), episode so far:")
                for h in history[-6:]:
                    print("   ", h[0], h[1] if h[0] == "poke" else (h[1], describe(h[2])))
                diffs = [f"{NAMES.get(a, f'${a:02X}')}: rom {rlo[a]:02X} c {clo[a]:02X}"
                         for a in CHECK_LO if clo[a] != rlo[a]]
                print("    lo:", diffs[:12])
                sd = [i2 for i2 in range(SIZE) if cscr[i2] != rscr[i2]]
                cd = [i2 for i2 in range(SIZE) if ccol[i2] != rcol[i2]]
                print(f"    screen diffs {len(sd)} at {sd[:10]}, colour diffs {len(cd)} at {cd[:10]}, "
                      f"$9005 rom {rvic:02X} c {cvic:02X}, stray {stray}, guard {guard}")
    for name, (tot, nbad) in counts.items():
        print(f"{name:9} {tot - nbad}/{tot} ok")
    print(f"total     {n - bad}/{n} ok")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
