"""Compare the C level generator with the original in VICE for random seeds.

For each seed: VICE runs the real game with that RND seed poked in before
line 0's SYS, and dumps Z%, MX/MY and the final seed at the start of level 1.
build/maze_check does the same in C. Usage:
    python3 tests/test_maze_vs_vice.py [N] [RANDOM_SEED] [PARALLEL]
"""
import json
import os
import random
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMAGE = os.path.join(ROOT, "orig", "Escape_from_Mount_Drash.d64")
GOLDEN = os.path.join(ROOT, "build", "golden")
CHECK = os.path.join(ROOT, "build", "maze_check")


def vice_dump(seed, port):
    out = os.path.join(GOLDEN, f"seed_{seed}.json")
    if not os.path.exists(out):
        subprocess.run([sys.executable, os.path.join(ROOT, "harness", "dump_level1.py"), IMAGE, out,
                        "--seed", seed, "--port", str(port)],
                       check=True, capture_output=True, timeout=600)
    return json.load(open(out))


def c_dump(seed):
    r = subprocess.run([CHECK, seed, "1", "0"], check=True, capture_output=True, text=True)
    return json.loads(r.stdout)


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 24
    rs = random.Random(int(sys.argv[2]) if len(sys.argv) > 2 else 7)
    par = int(sys.argv[3]) if len(sys.argv) > 3 else 4
    os.makedirs(GOLDEN, exist_ok=True)
    subprocess.check_call(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-DDRASH_NO_MACHINE", "-o", CHECK,
                           os.path.join(ROOT, "tests", "maze_check.c"),
                           os.path.join(ROOT, "src", "core", "maze.c"),
                           os.path.join(ROOT, "src", "core", "cbmfloat.c")])
    seeds = []
    for _ in range(n):
        exp = rs.choice([0x80, 0x80, 0x7F, 0x7E, 0x7D, 0x79])
        seeds.append(bytes([exp, rs.randint(0, 0x7F)] + [rs.randint(0, 255) for _ in range(3)]).hex())
    with ThreadPoolExecutor(par) as ex:
        vice = list(ex.map(lambda a: vice_dump(*a), [(s, 6600 + i) for i, s in enumerate(seeds)]))
    bad = 0
    for seed, v in zip(seeds, vice):
        c = c_dump(seed)
        k = len(c["MX"])
        ok = (c["Z"] == v["Z"] and c["MX"] == [int(x) for x in v["MX"][:k]]
              and c["MY"] == [int(x) for x in v["MY"][:k]] and c["seed_after"] == v["seed_after"])
        bad += not ok
        print(f"seed {seed}: {'ok' if ok else 'MISMATCH'}  after {c['seed_after']}")
    print(f"{n - bad}/{n} levels identical")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
