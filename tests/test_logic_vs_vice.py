"""Play the same scripted games in VICE and in the C core and compare state.

One key per GET statement, so the comparison does not depend on timing.
Screen cells written by the interrupt routine (the countdown digits) and
the exit tile's colour cycle are masked, since they depend on real time.

Usage: python3 tests/test_logic_vs_vice.py [N_RANDOM_GAMES] [GETS_PER_GAME] [SEED]
"""
import glob
import json
import os
import random
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMAGE = os.path.join(ROOT, "orig", "Escape_from_Mount_Drash.d64")
OUT = os.path.join(ROOT, "build", "logic")
RUNNER = os.path.join(ROOT, "build", "run_script")

RIGHT, DOWN, RET = 0x1D, 0x11, 0x0D
MASK_SCREEN = {0xE3, 0xE4, 0xE5}       # $10E3-$10E5 countdown digits
MASK_COLOR = {0x22}                    # $9422 exit tile colour cycle


def build():
    subprocess.check_call(["make", "-s", "-C", ROOT, "build/run_script"])


def scenarios(n, length, seed):
    r = random.Random(seed)
    out = {
        "idle": {"keys": [-1] * 3, "dump_at": [1]},
        "turns": {"keys": [RIGHT, RIGHT, -1, DOWN, ord("X"), RIGHT, -1, -1], "dump_at": [1, 2, 4, 5, 6]},
    }
    walk_keys = [RIGHT, DOWN, ord("X"), RET, RET, RET, -1, -1]
    for g in range(n):
        keys = []
        for _ in range(length):
            k = r.choice(walk_keys + [ord("Z"), ord("C")] + ([ord("B"), ord("T"), ord("S")] if r.random() < 0.05 else []))
            keys.append(k)
        out[f"walk{g}"] = {"keys": keys, "dump_at": list(range(0, length, max(1, length // 20)))}
    for path in sorted(glob.glob(os.path.join(ROOT, "build", "bot", "*.keys.json"))):
        keys = json.load(open(path))
        name = os.path.basename(path).split(".")[0]
        out[name] = {"keys": keys, "dump_at": list(range(0, len(keys), 50))}
    return out


def run_vice(name, sc, port):
    os.makedirs(OUT, exist_ok=True)
    sp = os.path.join(OUT, f"{name}.script.json")
    json.dump(sc, open(sp, "w"))
    out = os.path.join(OUT, f"{name}.vice.json")
    subprocess.run([sys.executable, os.path.join(ROOT, "harness", "run_script.py"), IMAGE, sp, out,
                    "--port", str(port), "--hold-timer"], check=True, capture_output=True, timeout=3600)
    return json.load(open(out))


def run_c(name, sc):
    sp = os.path.join(OUT, f"{name}.script.txt")
    with open(sp, "w") as f:
        f.write(" ".join(map(str, sc["dump_at"])) + " -999\n")
        f.write(" ".join(map(str, sc["keys"])) + "\n")
    r = subprocess.run([RUNNER, sp], check=True, capture_output=True, text=True)
    json.dump(json.loads(r.stdout), open(os.path.join(OUT, f"{name}.c.json"), "w"))
    return json.loads(r.stdout)


def compare(v, c):
    problems = []
    if len(v) != len(c):
        problems.append(f"dump count vice {len(v)} c {len(c)}")
    for dv, dc in zip(v, c):
        tag = f"get {dv['get']}"
        if dv["get"] != dc["get"]:
            problems.append(f"{tag}: c is at get {dc['get']}")
            break
        sv, sc = bytes.fromhex(dv["screen"]), bytes.fromhex(dc["screen"])
        bad = [i for i in range(506) if i not in MASK_SCREEN and sv[i] != sc[i]]
        if bad:
            problems.append(f"{tag}: screen differs at {len(bad)} cells, first row {bad[0] // 22} col {bad[0] % 22}"
                            f" (vice {sv[bad[0]]:02x} c {sc[bad[0]]:02x})")
        cv, cc = bytes.fromhex(dv["color"]), bytes.fromhex(dc["color"])
        badc = [i for i in range(506) if i not in MASK_COLOR and cv[i] != cc[i]]
        if badc:
            problems.append(f"{tag}: colour differs at {len(badc)} cells, first row {badc[0] // 22} col {badc[0] % 22}"
                            f" (vice {cv[badc[0]]:x} c {cc[badc[0]]:x})")
        if dv["rnd"] != dc["rnd"]:
            problems.append(f"{tag}: RND seed vice {dv['rnd']} c {dc['rnd']}")
        for k, val in dv["vars"].items():
            if val is not None and int(val) != dc["vars"][k]:
                problems.append(f"{tag}: {k} vice {val} c {dc['vars'][k]}")
        if dv["Z"] != dc["Z"]:
            problems.append(f"{tag}: Z% differs")
        if dv["MX"] != dc["MX"] or dv["MY"] != dc["MY"]:
            problems.append(f"{tag}: monster positions differ")
        if problems:
            break
    return problems


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 4
    length = int(sys.argv[2]) if len(sys.argv) > 2 else 300
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    build()
    scs = scenarios(n, length, seed)
    names = list(scs)
    with ThreadPoolExecutor(6) as ex:
        vice = dict(zip(names, ex.map(lambda a: run_vice(*a),
                                      [(nm, scs[nm], 6700 + i) for i, nm in enumerate(names)])))
    bad = 0
    for nm in names:
        c = run_c(nm, scs[nm])
        p = compare(vice[nm], c)
        last = vice[nm][-1]
        info = f"ended at line {last['line']} LV={last['vars']['LV']} P={last['vars']['P']}"
        print(f"{nm:8} {'ok' if not p else 'MISMATCH'}  ({len(vice[nm])} dumps, {info})")
        for line in p[:5]:
            print("    " + line)
        bad += bool(p)
    print(f"{len(names) - bad}/{len(names)} games identical")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
