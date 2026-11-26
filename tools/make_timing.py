"""Build src/core/timing_table.h from profiles of the original.

Plays the recorded bot games (build/bot/*.keys.json) on the real ROMs in
py65, plus a few runs with test-only pokes to reach rare paths (time-out),
and records the cycles of every statement dispatch. Then fits:

    cycles = base[line, stmt, outcome] + sum_c K[c] * chars_of_class_c

with one base per statement (per IF outcome for IF statements) and global
per-character costs K for printable characters, cursor-right, cursor-down
and other control codes. String garbage collection time is removed from the
statement costs and summarized separately.

Usage: python3 tools/make_timing.py [MAX_GETS_PER_GAME]
"""
import glob
import json
import os
import sys
from collections import defaultdict

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from profile_basic import BasicProfiler, CURLIN  # noqa: E402
from stmt_map import program_lines, stmt_starts  # noqa: E402
from extract_data import d64_files  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
D64 = os.path.join(ROOT, "orig", "Escape_from_Mount_Drash.d64")
TOK_IF, TOK_THEN, TOK_GOTO = 0x8B, 0xA7, 0x89


def if_statements(prg):
    """(line, stmt) -> THEN/GOTO target line or None, for IF statements."""
    out = {}
    lines = list(program_lines(prg))
    for idx, (ln, _addr, body) in enumerate(lines):
        st = stmt_starts(body)
        for k, a in enumerate(st):
            if body[a:a + 1] != bytes([TOK_IF]):
                continue
            end = st[k + 1] if k + 1 < len(st) else len(body)
            seg = body[a:end]
            target = None
            for tok in (TOK_THEN, TOK_GOTO):
                j = seg.find(bytes([tok]))
                if j >= 0:
                    digits = bytes(c for c in seg[j + 1:] if 0x30 <= c <= 0x39)
                    if digits and all(0x30 <= c <= 0x39 or c == 0x20 for c in seg[j + 1:]):
                        target = int(digits)
            nxt = lines[idx + 1][0] if idx + 1 < len(lines) else None
            out[(ln, k)] = (target, nxt)
    return out


ALIASES = {
    (40001, 1): (40006, 0),     # B$="..." like B$=" "
    (51130, 1): (51120, 1),     # XM=XM+2
}


def apply_aliases(rows):
    have = {(ln, k): (oc, c) for ln, k, oc, c, n in rows}
    for miss, src in ALIASES.items():
        if miss not in have and src in have:
            rows.append((miss[0], miss[1], -1, have[src][1], 0))
    return sorted(rows)


def profile(max_gets):
    recs = []
    games = sorted(glob.glob(os.path.join(ROOT, "build", "bot", "*.keys.json")))
    games += sorted(glob.glob(os.path.join(ROOT, "build", "logic", "walk*.script.json")))
    for path in games:
        keys = json.load(open(path))
        keys = (keys["keys"] if isinstance(keys, dict) else keys)[:max_gets]
        p = BasicProfiler(D64)
        p.boot()
        recs += p.run(lambda n, pr: keys[n] if n < len(keys) else -1, len(keys))
        print(f"  {os.path.basename(path)}: {len(recs)} records so far", file=sys.stderr)
    # time-out path: force TM=0 at the 30th GET of a short game
    p = BasicProfiler(D64)
    p.boot()

    def on_get(n, pr):
        if n == 30:
            pr.mpu.memory[0x3FE7] = 0
    recs += p.run(lambda n, pr: -1, 200, on_get=on_get)
    return recs


def main():
    max_gets = int(sys.argv[1]) if len(sys.argv) > 1 else 100000
    prg = d64_files(D64)["DRASH2"]
    ifs = if_statements(prg)
    recs = profile(max_gets)

    # group key: (line, stmt, outcome) ; outcome -1 for non-IF statements
    groups = defaultdict(list)
    gc_events = []
    for i, (ln, k, cyc, nch, gc, cls) in enumerate(recs[:-1]):
        if ln < 0:
            continue
        outcome = -1
        if (ln, k) in ifs:
            target, nxt = ifs[(ln, k)]
            ln2, k2 = recs[i + 1][0], recs[i + 1][1]
            taken = (ln2 == ln and k2 == k + 1) or (target is not None and ln2 == target and ln2 != nxt)
            outcome = 1 if taken else 0
        if gc:
            gc_events.append(gc)
        groups[(ln, k, outcome)].append((cyc - gc, cls))

    # fixed-effects least squares for the per-character costs
    xs, ys = [], []
    for g, v in groups.items():
        if len(v) < 2:
            continue
        x = np.array([c for _, c in v], dtype=float)
        y = np.array([c for c, _ in v], dtype=float)
        xs.append(x - x.mean(axis=0))
        ys.append(y - y.mean())
    X, Y = np.vstack(xs), np.concatenate(ys)
    K, *_ = np.linalg.lstsq(X, Y, rcond=None)
    K = np.round(K).astype(int)
    print("per-character cycles (printable, right, down, other):", K.tolist(), file=sys.stderr)

    rows = []
    worst = []
    for (ln, k, oc), v in sorted(groups.items()):
        x = np.array([c for _, c in v], dtype=float)
        y = np.array([c for c, _ in v], dtype=float)
        base = y - x @ K
        rows.append((ln, k, oc, int(round(base.mean())), len(v)))
        spread = float(base.std()) if len(v) > 1 else 0.0
        worst.append((spread, ln, k, oc, len(v)))
    worst.sort(reverse=True)
    print("largest residual spreads (cycles, line, stmt, outcome, n):", file=sys.stderr)
    for w in worst[:12]:
        print("   %8.0f  %5d %2d %2d %6d" % w, file=sys.stderr)

    # coverage report: statements never seen
    seen = {(ln, k) for ln, k, _, _, _ in rows}
    missing = []
    for ln, _addr, body in program_lines(prg):
        if 0 < ln < 110:
            continue
        for k in range(len(stmt_starts(body))):
            if (ln, k) not in seen:
                missing.append((ln, k))
    print(f"statements never executed in the profile: {len(missing)}", file=sys.stderr)
    print("   " + " ".join(f"{a}:{b}" for a, b in missing), file=sys.stderr)

    # statements the profile did not reach: borrow the cost of an equivalent one
    rows = apply_aliases(rows)

    gc_mean = int(np.mean(gc_events)) if gc_events else 0
    out = os.path.join(ROOT, "src", "core", "timing_table.h")
    with open(out, "w") as f:
        f.write("/* Generated by tools/make_timing.py from profiles of the original program\n"
                " * on the VIC-20 ROMs (py65, cycle-counted). Do not edit by hand.\n"
                " * Cost of one statement dispatch, excluding printed characters and string\n"
                " * garbage collection. outcome: -1 any, 0 IF false, 1 IF true. */\n")
        f.write("#ifndef TIMING_TABLE_H\n#define TIMING_TABLE_H\n#include <stdint.h>\n\n")
        f.write(f"#define T_CH_PRINT {K[0]}\n#define T_CH_RIGHT {K[1]}\n#define T_CH_DOWN {K[2]}\n#define T_CH_OTHER {K[3]}\n")
        f.write(f"#define T_GC {gc_mean}     /* mean garbage collection, {len(gc_events)} events */\n\n")
        f.write("typedef struct { uint16_t line; int8_t stmt, outcome; int32_t cycles; } t_stmt_entry;\n")
        f.write(f"#define T_STMT_COUNT {len(rows)}\n")
        f.write("static const t_stmt_entry t_stmt_table[T_STMT_COUNT] = {\n")
        for ln, k, oc, base, n in rows:
            f.write(f"    {{{ln}, {k}, {oc}, {max(base, 1)}}},  /* n={n} */\n")
        f.write("};\n\n#endif\n")
    print(f"wrote {out}: {len(rows)} entries", file=sys.stderr)


if __name__ == "__main__":
    main()
