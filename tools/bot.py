"""A simple player for test and profiling runs: walks to the keys and the
exit along a shortest path (BFS over Z%), fights randomly. Works on any
memory reader with mem(a, b) -> bytes (py65 profiler or VICE)."""
import os
import random
import sys
from collections import deque

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "harness"))
from basicmem import BasicMemory  # noqa: E402

RIGHT, DOWN, RET = 0x1D, 0x11, 0x0D
DIRS = [(0, -1), (1, 0), (0, 1), (-1, 0)]   # F = 0 N, 1 E, 2 S, 3 W


class Bot:
    def __init__(self, seed=1, idle=0.2, spells=0.02):
        self.r = random.Random(seed)
        self.idle = idle
        self.spells = spells

    @staticmethod
    def combat_step(xm, xp, pp, d, k):
        """Lines 51060-51130 for key k with this iteration's D."""
        if k == RIGHT:
            pp = 1
            if xp < 13:
                xp += 1
        elif k == DOWN:
            pp = 1
            if xp > 2:
                xp -= 1
        elif k == ord("C"):
            pp = 2
        elif k == ord("X"):
            pp = 1
        elif k == ord("Z"):
            pp = 0
        xm -= 1
        if d < 2 and pp == 0 and xm < 18:
            xm += 2
        if 1 < d < 4 and pp == 1 and xm < 18:
            xm += 2
        if d == 4 and pp == 2 and xm < 18:
            xm += 2
        return xm, xp, pp

    def combat_key(self, xm, xp, pp, d):
        """Shortest key sequence to a kill (D=3 with thrust) that never lets
        D go negative, where the monster could hit."""
        keys = [RIGHT, DOWN, ord("C"), ord("X"), ord("Z"), -1]
        start = []
        for k in keys:
            s = self.combat_step(xm, xp, pp, d, k)
            start.append((s, k))
        seen = set()
        q = deque()
        for s, k in start:
            q.append((s, k, 0))
        while q:
            (sxm, sxp, spp), first, depth = q.popleft()
            nd = sxm - sxp - 6 - (spp == 2)
            if nd == 3 and spp == 2:
                return first
            if nd < 0 or depth > 12 or (sxm, sxp, spp) in seen:
                continue
            seen.add((sxm, sxp, spp))
            for k in keys:
                q.append((self.combat_step(sxm, sxp, spp, nd, k), first, depth + 1))
        return max(keys, key=lambda k: (lambda s: s[0] - s[1])(self.combat_step(xm, xp, pp, d, k)))

    def key(self, mem, line):
        r = self.r
        if line == 51050:                        # combat
            sv = BasicMemory(mem).simple_vars()
            return self.combat_key(int(sv["XM"]), int(sv["XP"]), int(sv["PP"]), int(sv["D"]))
        if r.random() < self.idle:
            return -1
        if r.random() < self.spells:
            return ord(r.choice("BTS"))
        bm = BasicMemory(mem)
        sv = bm.simple_vars()
        zd, zv = bm.arrays()["Z%"]
        z = lambda x, y: zv[x + y * zd[0]]
        x, y, f, dd = int(sv["X"]), int(sv["Y"]), int(sv["F"]), int(sv.get("DD", -1))
        targets = {(2, 2)} if dd < 0 else {(a, b) for a in range(13) for b in range(13) if z(a, b) == 3}
        if not targets:
            targets = {(2, 2)}
        prev = {(x, y): None}
        q = deque([(x, y)])
        goal = None
        while q:
            c = q.popleft()
            if c in targets and c != (x, y):
                goal = c
                break
            for dx, dy in DIRS:
                n = (c[0] + dx, c[1] + dy)
                if 1 <= n[0] <= 11 and 1 <= n[1] <= 11 and n not in prev and z(*n) != 0:
                    prev[n] = c
                    q.append(n)
        if goal is None:
            return r.choice([RIGHT, DOWN, ord("X"), RET])
        step = goal
        while prev[step] != (x, y):
            step = prev[step]
        want = DIRS.index((step[0] - x, step[1] - y))
        if want == f:
            return RET
        if want == (f + 1) % 4:
            return RIGHT
        if want == (f + 3) % 4:
            return DOWN
        return ord("X")
