"""C keyboard model vs the KERNAL key scan ($EB1E) run in py65 with an
emulated key matrix: same buffer contents and repeat timing per jiffy,
with POKE649,1 (one-key buffer) and POKE650,128 (all keys repeat)."""
import os
import random
import subprocess
import sys

from py65.devices.mpu6502 import MPU
from py65.memory import ObservableMemory

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASIC = os.path.join(ROOT, "orig", "rom", "basic-901486-01.bin")
KERNAL = os.path.join(ROOT, "orig", "rom", "kernal.901486-06.bin")
RETURN_COL, RETURN_ROW = 0, 3      # matrix position read as RETURN? (any fixed key works)


def rom_run(pattern, drain):
    mpu = MPU()
    mem = ObservableMemory(subject=mpu.memory)
    mpu.memory = mem
    for i, b in enumerate(open(BASIC, "rb").read()):
        mem[0xC000 + i] = b
    for i, b in enumerate(open(KERNAL, "rb").read()):
        mem[0xE000 + i] = b
    st = {"col": 0xFF, "down": False}
    mem.subscribe_to_write([0x9120], lambda a, v: st.__setitem__("col", v))
    mem.subscribe_to_read([0x9121], lambda a: (0xFF ^ (1 << RETURN_ROW))
                          if st["down"] and not (st["col"] >> RETURN_COL) & 1 else 0xFF)
    # KERNAL state as after CINT: XMAX, DELAY, KOUNT, then the game's POKEs
    mem[0x0289], mem[0x028C], mem[0x028B] = 10, 10, 4
    mem[0x028F], mem[0x0290] = 0xDC, 0xEB          # KEYLOG vector
    mem[0xC5] = 64
    mem[0x0289] = 1
    mem[0x028A] = 128
    for i, b in enumerate([0x20, 0x1E, 0xEB, 0xEA]):  # JSR $EB1E
        mem[0x300 + i] = b
    out = []
    for j, ch in enumerate(pattern):
        st["down"] = ch == "1"
        mpu.pc, mpu.sp = 0x300, 0xFF
        while mpu.pc != 0x303:
            mpu.step()
        got = 0
        if drain and j % drain == 0 and mem[0xC6]:
            mem[0xC6] -= 1                         # GET takes the key
            got = 1
        out.append((mem[0xC6], got))
    return out


def main():
    subprocess.check_call(["make", "-s", "-C", ROOT, "build/key_check"])
    r = random.Random(1)
    cases = [("1" * 120, 0), ("1" * 120, 1), ("1" * 120, 7), ("10" * 40 + "1" * 60, 3)]
    for _ in range(20):
        pat = "".join(r.choice("0111") * r.randint(1, 30) for _ in range(12))
        cases.append((pat, r.choice([0, 1, 2, 5, 13])))
    bad = 0
    for pat, drain in cases:
        c = subprocess.run([os.path.join(ROOT, "build", "key_check"), pat, str(drain)],
                           capture_output=True, text=True, check=True).stdout
        cw = [tuple(map(int, line.split())) for line in c.splitlines()]
        rw = rom_run(pat, drain)
        bad += cw != rw
        if cw != rw:
            j = next(i for i in range(len(cw)) if cw[i] != rw[i])
            print(f"  mismatch at jiffy {j}: rom {rw[j]} c {cw[j]} (pattern {pat[:40]}..., drain {drain})")
    print(f"{len(cases) - bad}/{len(cases)} key patterns identical")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
