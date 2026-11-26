"""Compare game timing between the original in VICE and the timed C core.

Uses the scripted games of test_logic_vs_vice.py (one key per GET). VICE
reports its jiffy clock at each GET; the C core reports its cycle counter.
Both are converted to seconds since the first GET, and the test reports the
drift over the whole game and the error on each interval between dumps.

Usage: python3 tests/test_timing_vs_vice.py [GAME ...]   (default: all in build/logic)
Run test_logic_vs_vice.py first so the VICE dumps exist.
"""
import glob
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "build", "logic")
RUNNER = os.path.join(ROOT, "build", "run_script")
JIFFY_S = 17035 / 1022727          # NTSC VIA timer period


def main():
    subprocess.check_call(["make", "-s", "-C", ROOT, "build/run_script"])
    names = sys.argv[1:] or sorted(os.path.basename(p).split(".")[0]
                                   for p in glob.glob(os.path.join(OUT, "*.vice.json")))
    worst = 0.0
    for nm in names:
        vice = json.load(open(os.path.join(OUT, f"{nm}.vice.json")))
        if "ti" not in vice[0]:
            print(f"{nm}: VICE dumps have no clock; rerun test_logic_vs_vice.py")
            continue
        r = subprocess.run([RUNNER, os.path.join(OUT, f"{nm}.script.txt"), "--timed"],
                           check=True, capture_output=True, text=True)
        c = json.loads(r.stdout)
        tv = [(d["ti"] - vice[0]["ti"]) * JIFFY_S for d in vice]
        tc = [d["t"] - c[0]["t"] for d in c]
        n = min(len(tv), len(tc))
        if n < 2:
            continue
        total_err = (tc[n - 1] - tv[n - 1]) / tv[n - 1] * 100 if tv[n - 1] else 0.0
        seg = []
        for i in range(1, n):
            dv, dc = tv[i] - tv[i - 1], tc[i] - tc[i - 1]
            if dv > 0.5:
                seg.append((dc - dv) / dv * 100)
        seg_txt = (f"intervals: mean {sum(seg) / len(seg):+.1f}%, worst {max(seg, key=abs):+.1f}%"
                   if seg else "no long intervals")
        print(f"{nm:8} VICE {tv[n - 1]:7.1f} s   C {tc[n - 1]:7.1f} s   drift {total_err:+.2f}%   {seg_txt}")
        if tv[n - 1] >= 10:                  # shorter games are within a jiffy anyway
            worst = max(worst, abs(total_err))
    print(f"worst total drift (games of 10 s or more): {worst:.2f}%")
    sys.exit(1 if worst > 1.0 else 0)


if __name__ == "__main__":
    main()
