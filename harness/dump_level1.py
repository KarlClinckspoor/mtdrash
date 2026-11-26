"""Boot the original in VICE and dump the game state at the start of level 1.

Stops twice:
  1. at SYS16064 ($3EC0, line 0), before any RND call: records the RND seed
     ($8B-$8F), and optionally overwrites it with --seed;
  2. when BASIC writes TM=101 ($3FE7, line 10140): the maze and the monster
     positions are generated, the player is not placed yet.

Writes a JSON file with the seed, Z%, MX/MY, CT, LV, screen and color memory.

Usage: python3 dump_level1.py IMAGE.d64 OUT.json [--seed HEX10] [--vice-seed N]
"""
import argparse
import json
import sys

from vicemon import Vice, OP_EXEC, OP_STORE
from basicmem import BasicMemory

SYS_ADDR = 0x3EC0
TM_ADDR = 0x3FE7
RND_SEED = 0x8B


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("out")
    ap.add_argument("--seed", help="10 hex digits to write into $8B-$8F before the game starts")
    ap.add_argument("--vice-seed", type=int, help="VICE random seed (RAM init pattern etc.)")
    ap.add_argument("--port", type=int, default=6502)
    ap.add_argument("--log")
    a = ap.parse_args()

    extra = ["-seed", str(a.vice_seed)] if a.vice_seed is not None else []
    with Vice(port=a.port, extra_args=extra, log=a.log) as v:
        cp_sys = v.checkpoint(SYS_ADDR, op=OP_EXEC)
        v.autostart(a.image)
        # autostart resets the machine; wait for line 0's SYS16064
        while True:
            v.run_until_checkpoint(timeout=300)
            if v.registers().get(3) == SYS_ADDR:      # register id 3 = PC
                break
        v.delete_checkpoint(cp_sys)
        boot_seed = v.mem_get(RND_SEED, RND_SEED + 4).hex()
        if a.seed:
            v.mem_set(RND_SEED, bytes.fromhex(a.seed))
        start_seed = v.mem_get(RND_SEED, RND_SEED + 4).hex()

        cp_tm = v.checkpoint(TM_ADDR, op=OP_STORE)
        for _ in range(1000):
            v.run_until_checkpoint(timeout=300)
            if v.peek(TM_ADDR) == 101:
                break
        else:
            sys.exit("TM never became 101")
        v.delete_checkpoint(cp_tm)

        bm = BasicMemory(v.mem_get)
        sv = bm.simple_vars()
        arr = bm.arrays()
        zdims, zvals = arr["Z%"]
        z = [[zvals[i + j * zdims[0]] for j in range(zdims[1])] for i in range(zdims[0])]
        out = {
            "boot_seed": boot_seed,
            "start_seed": start_seed,
            "seed_after": v.mem_get(RND_SEED, RND_SEED + 4).hex(),
            "LV": sv.get("LV"), "CT": sv.get("CT"),
            "Z": z,                                   # Z[x][y], as Z%(x,y)
            "MX": arr["MX"][1], "MY": arr["MY"][1],
            "screen": v.mem_get(0x1000, 0x11FD).hex(),
            "color": bytes(b & 0x0F for b in v.mem_get(0x9400, 0x95FD)).hex(),
        }
    with open(a.out, "w") as f:
        json.dump(out, f)
    print(f"boot seed {boot_seed}, start seed {start_seed}, after {out['seed_after']}, "
          f"LV={out['LV']} CT={out['CT']}")
    for y in range(13):
        print("".join("#" if z[x][y] == 0 else "." for x in range(13)))


if __name__ == "__main__":
    main()
