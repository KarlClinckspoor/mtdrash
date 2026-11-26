"""Record bot games (one key per GET) by playing the original in py65.
Usage: python3 tools/make_bot_games.py N_GAMES GETS [SEED0]"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from profile_basic import BasicProfiler, CURLIN  # noqa: E402
from bot import Bot  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

def main():
    n, gets = int(sys.argv[1]), int(sys.argv[2])
    seed0 = int(sys.argv[3]) if len(sys.argv) > 3 else 100
    os.makedirs(os.path.join(ROOT, "build", "bot"), exist_ok=True)
    for g in range(n):
        p = BasicProfiler(os.path.join(ROOT, "orig", "Escape_from_Mount_Drash.d64"))
        p.boot()
        bot = Bot(seed=seed0 + g)
        recs = p.run(lambda k, pr: bot.key(pr.mem, pr.peek16(CURLIN)), gets)
        lv = max((r[0] for r in recs if r[0] == 20100), default=0)
        json.dump(p.keys_used, open(os.path.join(ROOT, "build", "bot", f"bot{seed0 + g}.keys.json"), "w"))
        levels = sum(1 for r in recs if r[0] == 20100 and r[1] == 0)
        print(f"bot{seed0 + g}: {len(p.keys_used)} keys, {levels} level-ups, {sum(1 for r in recs if r[0] == 110)} game starts")

main()
