"""Fuzz the C float model against the VIC-20 BASIC ROM running in py65.

Usage: python3 tests/test_cbmfloat.py [N_PER_OP] [SEED]
Builds build/libcbmfloat.so if needed. Exits non-zero on any mismatch.
"""
import ctypes
import os
import random
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from romoracle import RomOracle, OPS  # noqa: E402

LIB = os.path.join(ROOT, "build", "libcbmfloat.so")
SRC = [os.path.join(ROOT, "src", "core", "cbmfloat.c"), os.path.join(ROOT, "tests", "cbmfloat_shim.c")]

# zero-page cells that belong to the float routines
CHECK = list(range(0x26, 0x2B)) + [0x07, 0x56] + list(range(0x61, 0x71)) + list(range(0x8B, 0x90))


def build():
    os.makedirs(os.path.dirname(LIB), exist_ok=True)
    if not os.path.exists(LIB) or any(os.path.getmtime(s) > os.path.getmtime(LIB) for s in SRC):
        subprocess.check_call(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-shared", "-fPIC",
                               "-o", LIB] + SRC)
    lib = ctypes.CDLL(LIB)
    lib.shim_op.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int, ctypes.c_int]
    lib.shim_op.restype = ctypes.c_int
    return lib


def rand_exp(r):
    k = r.random()
    if k < 0.05:
        return 0
    if k < 0.75:
        return r.randint(0x78, 0x98)        # everyday magnitudes
    return r.randint(1, 255)


def rand_sign(r):
    return r.choice([0x00, 0xFF, r.randint(0, 255)])


def rand_mant(r):
    k = r.random()
    if k < 0.15:                             # small integers and exact values
        return [0x80 | r.randint(0, 0x7F), 0, 0, 0]
    if k < 0.25:
        return [0x80 | r.randint(0, 0x7F), r.randint(0, 255), 0, 0]
    return [0x80 | r.randint(0, 0x7F)] + [r.randint(0, 255) for _ in range(3)]


def rand_state(r, related=None):
    zp = bytearray(256)
    zp[0x61] = rand_exp(r)
    zp[0x62:0x66] = bytes(rand_mant(r))
    zp[0x66] = rand_sign(r)
    zp[0x70] = r.choice([0, 0, r.randint(0, 255)])
    zp[0x68] = 0 if r.random() < 0.9 else r.choice([0xFF, r.randint(0, 255)])
    zp[0x69] = rand_exp(r)
    zp[0x6A:0x6E] = bytes(rand_mant(r))
    zp[0x6E] = rand_sign(r)
    zp[0x6F] = zp[0x6E] ^ zp[0x66]
    zp[0x8B] = r.choice([0x80, 0x7F, 0x7E, r.randint(0x60, 0x81)])
    zp[0x8C:0x90] = bytes(r.randint(0, 255) for _ in range(4))
    mem = bytearray([rand_exp(r)] + rand_mant(r))
    mem[1] = (mem[1] & 0x7F) | (rand_sign(r) & 0x80)
    if r.random() < 0.3:                     # operands close to each other
        if r.random() < 0.5:
            mem[0] = zp[0x61]
            mem[1] = (zp[0x62] & 0x7F) | (mem[1] & 0x80)
        else:
            zp[0x69] = zp[0x61]
            zp[0x6A] = zp[0x62]
    return zp, mem


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 2000
    seed = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    r = random.Random(seed)
    lib = build()
    rom = RomOracle()
    total_bad = 0
    for opi, name in enumerate(OPS):
        bad = 0
        for i in range(n):
            zp, mem = rand_state(r)
            a = r.randint(0, 255) if name == "GIVAYF" else 0
            y = r.randint(0, 255) if name == "GIVAYF" else 0
            if name == "GIVAYF" and r.random() < 0.5:
                a = r.choice([0, 0xFF])
            rzp, rmem, ra, rerr = rom.call(name, zp, mem, a=a, y=y)
            czp = ctypes.create_string_buffer(bytes(zp), 256)
            cmem = ctypes.create_string_buffer(bytes(mem), 5)
            cres = lib.shim_op(opi, czp, cmem, a, y)
            czp_b, cmem_b = czp.raw[:256], cmem.raw[:5]
            if name == "FCOMP":
                ok = cres == ra
            elif rerr or cres:
                ok = rerr == cres
            else:
                ok = all(czp_b[k] == rzp[k] for k in CHECK)
                if name == "MOVMF":
                    ok = ok and cmem_b == rmem
            if not ok:
                bad += 1
                if bad <= 3:
                    diff = [f"${k:02X}: rom {rzp[k]:02X} c {czp_b[k]:02X}" for k in CHECK if czp_b[k] != rzp[k]]
                    print(f"  {name} mismatch: zp61-70={bytes(zp[0x61:0x71]).hex()} "
                          f"arg={bytes(zp[0x69:0x6F]).hex()} mem={bytes(mem).hex()} "
                          f"rom err={rerr} a={ra:02X}  c res={cres}  {diff[:6]}")
        total_bad += bad
        print(f"{name:7} {n - bad}/{n} ok")
    sys.exit(1 if total_bad else 0)


if __name__ == "__main__":
    main()
