"""Play the original in VICE with one scripted key per GET statement.

Script (JSON): {"keys": [k0, k1, ...], "dump_at": [n0, n1, ...]}
  keys[i] is the PETSCII code GET number i returns (-1: no key).
  A state dump is taken just before GET number n for each n in dump_at,
  and once more when the keys run out.
Output (JSON): list of dumps.

Usage: python3 run_script.py IMAGE.d64 SCRIPT.json OUT.json [--port N]
"""
import argparse
import json
import sys

from vicemon import Vice, OP_EXEC
from basicmem import BasicMemory

GET_HANDLER = 0xCB7B
CURLIN = 0x39


def dump(v, n):
    bm = BasicMemory(v.mem_get)
    sv = bm.simple_vars()
    arr = bm.arrays()
    zd, zv = arr["Z%"]
    return {
        "get": n,
        "line": v.peek16(CURLIN),
        "ti": int.from_bytes(v.mem_get(0xA0, 0xA2), "big"),
        "screen": v.mem_get(0x1000, 0x11FD).hex(),
        "color": bytes(b & 0x0F for b in v.mem_get(0x9400, 0x95FD)).hex(),
        "rnd": v.mem_get(0x8B, 0x8F).hex(),
        "vars": {k: sv.get(k) for k in ("X", "Y", "F", "LV", "P", "SI", "DD", "SS", "CT", "XP", "XM", "PP", "MP")},
        "MX": [int(a) for a in arr["MX"][1]], "MY": [int(a) for a in arr["MY"][1]],
        "Z": [[zv[i + j * zd[0]] for j in range(zd[1])] for i in range(zd[0])],
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("script")
    ap.add_argument("out")
    ap.add_argument("--port", type=int, default=6520)
    ap.add_argument("--log")
    ap.add_argument("--hold-timer", action="store_true",
                    help="keep the countdown from expiring (C runs ignore time)")
    a = ap.parse_args()
    script = json.load(open(a.script))
    keys, dump_at = script["keys"], set(script.get("dump_at", []))
    dumps = []
    with Vice(port=a.port, log=a.log) as v:
        v.checkpoint(GET_HANDLER, op=OP_EXEC)
        v.autostart(a.image)
        n = 0
        while True:
            v.run_until_checkpoint(timeout=600)
            line = v.peek16(CURLIN)
            if line not in (30000, 51050):
                continue                       # the loader's GET, if any
            if n in dump_at:
                dumps.append(dump(v, n))
            if n >= len(keys):
                dumps.append(dump(v, n))
                break
            if a.hold_timer and v.peek(0x3FE7) and v.peek(0x3FE7) < 60:
                v.mem_set(0x3FE7, b"\x65")
            k = keys[n]
            if k < 0:
                v.mem_set(0xC6, b"\x00")
            else:
                v.mem_set(0x0277, bytes([k]))
                v.mem_set(0xC6, b"\x01")
            n += 1
    json.dump(dumps, open(a.out, "w"))
    print(f"{len(dumps)} dumps, {n} GETs", file=sys.stderr)


if __name__ == "__main__":
    main()
