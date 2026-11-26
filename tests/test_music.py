"""C music player (src/core/machine.c) vs DRASH1's own routine at $3F03,
run in py65: identical sound-register writes, jiffy by jiffy, for all songs."""
import os
import subprocess
import sys

from py65.devices.mpu6502 import MPU
from py65.memory import ObservableMemory

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from extract_data import d64_files  # noqa: E402

J = 4000


def rom_writes(d1, pf):
    mpu = MPU()
    mem = ObservableMemory(subject=mpu.memory)
    mpu.memory = mem
    for i, b in enumerate(d1):
        mem[0x3400 + i] = b
    writes, jiffy = [], [0]
    mem.subscribe_to_write(list(range(0x900A, 0x900D)), lambda a, v: writes.append((jiffy[0], a - 0x900A, v)))
    for i, b in enumerate([0x20, 0xC0, 0x3E, 0xEA]):     # JSR $3EC0 (install)
        mem[0x300 + i] = b
    mem[0x314], mem[0x315] = 0x31, 0xEA
    mpu.pc = 0x300
    while mpu.pc != 0x303:
        mpu.step()
    mem[0x3F61] = pf
    for i, b in enumerate([0x20, 0x03, 0x3F, 0xEA]):     # JSR $3F03
        mem[0x320 + i] = b
    for j in range(J):
        jiffy[0] = j
        mpu.pc, mpu.sp = 0x320, 0xFF
        while mpu.pc != 0x323:
            mpu.step()
    return writes


def rom_timer(d1, tm, n):
    """Run the whole game IRQ handler ($3EF4 up to its JMP $EABF) per jiffy."""
    mpu = MPU()
    m = mpu.memory
    for i, b in enumerate(d1):
        m[0x3400 + i] = b
    m[0x3FE7] = tm
    for a in (0x10E3, 0x10E4, 0x10E5):
        m[a] = 0x20                      # the C screen starts as spaces
    out = []
    for j in range(n):
        mpu.pc, mpu.sp = 0x3EF4, 0xFF
        while mpu.pc != 0x3F00:
            mpu.step()
        out.append((j, m[0x3FE7], m[0x10E3], m[0x10E4], m[0x10E5], m[0x9422] & 15))
    return out


def main():
    subprocess.check_call(["make", "-s", "-C", ROOT, "build/music_check"])
    d1 = d64_files(os.path.join(ROOT, "orig", "Escape_from_Mount_Drash.d64"))["DRASH1"][2:]
    bad = 0
    for pf in range(8):
        out = subprocess.run([os.path.join(ROOT, "build", "music_check"), str(pf), str(J)],
                             capture_output=True, text=True, check=True).stdout
        cw = [tuple(map(int, line.split())) for line in out.splitlines() if line.strip()]
        rw = rom_writes(d1, pf)
        ok = cw == rw
        bad += not ok
        print(f"song {pf}: {len(rw)} writes, {'identical' if ok else 'MISMATCH'}")
    n = 120 * 105
    out = subprocess.run([os.path.join(ROOT, "build", "music_check"), "5", str(n), "101"],
                         capture_output=True, text=True, check=True).stdout
    c = [tuple(map(int, line.split())) for line in out.splitlines() if line.strip()]
    r = rom_timer(d1, 101, n)
    ok = c == r
    bad += not ok
    print(f"countdown 101->0 and exit colour, {n} jiffies: {'identical' if ok else 'MISMATCH'}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
