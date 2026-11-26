# Escape from Mt. Drash: game mechanics

How *Ultima: Escape from Mt. Drash* (VIC-20, Sierra On-Line 1983, Keith
Zabalaoui) works, read from the original BASIC (`DRASH2`) and machine code
(`DRASH1`). Line numbers in brackets, like [10070], refer to the BASIC.
Wherever this document makes a claim that can be tested, it was checked
against the C core, which matches the original in VICE (`docs/PLAN.md`
Section 4). The checks are listed in Section 13.

Contents:
1. The screen
2. Controls and turns
3. The maze
4. Levels
5. Map, fog and the 3D view
6. Monsters
7. Combat
8. Spells
9. Time, lives, ranks, winning and losing
10. Randomness
11. Music and sound
12. Quirks and bugs
13. How this was checked

---

## 1. The screen

The VIC-20 screen is 22 columns by 23 rows. The game draws everything with
`PRINT` and cursor codes. Below are two screens from the reference runs in
VICE, with PETSCII graphics replaced by the nearest Unicode characters
(approximate).

Level 1, at the start:

```
         ◢████████████     rows 0-9, cols 0-9:   3D view
        ◢███▒██╳██████     rows 0-10, cols 10-21: map
██◣    ◢██████████████        ▒ exit (colour cycles)
███◣  ◢███████████████        ╳ monster (red)
████ ◢████████████████        ○ you (blue)
████?◥█████████████╳██        █ unexplored (red)
███◤  ◥███████████████
██◤    ◥███████████  █        blank = corridor you have seen
        ◥███████████ █
         ◥█████████ ○█
NORTH  100████████████     row 10: compass, timer
█████████○○○██████████     row 11: lives (○○○)
                           rows 12-20: rankings, or the combat arena
 RANKINGS:
...
       QWIMBY              your rank in white, the rest purple
...
██████████████████████     row 21
LEVEL 1                    row 22: status line
```

Combat (level 3, a Floating Orb):

```
                           rows 12-20 are cleared every combat round
             * *
    ╭╮     ● ? ? ●         monster: row 14, column XM
    ╰╯  ┼── ╲◢█◣╱
  ?╱◥◤??     ?●?           you: row 15, column XP (here thrusting)
    ??      ╱◥ ◤╲
    ╱╲     ●     ●
  ?╱  ?
██████████████████████
   A FLOATING ORB!!
```

Map tile (x, y) is drawn at column x+10, row y−1. The timer digits are
written by the interrupt routine straight into screen memory ($10E3–$10E5).
The exit cell's colour is cycled by the same interrupt (Section 11).

## 2. Controls and turns

The game is turn-based. Monsters move once after each of your actions, not
on a clock. Only the timer and combat run in real time.

| Key | Action | Costs a turn? |
|---|---|---|
| RETURN | Step forward one tile (half a cell) [30015]. With a wall directly ahead you stay put, but the step sound still plays [30010] | yes |
| CRSR → | Turn right [30020] | yes |
| CRSR ↓ | Turn left [30030] | yes |
| X | Turn around [30035] | yes |
| B | Blast spell | yes |
| T | Teleport spell | yes |
| S | Sleep spell | **no** [30069] |
| B/T/S with no spells left | Nothing happens | yes [30039] |
| any other key, or no key | Ignored | no |

On the VIC-20, CRSR → and CRSR ↓ are the unshifted cursor keys. The game
sets the keyboard buffer to one key (`POKE649,1`). The loader makes every
key auto-repeat (`POKE650,128`), so holding RETURN walks.

"Costs a turn" means the action ends at line 20000: the view is redrawn
and then every monster takes its move (line 3100, Section 6). One action
takes about 0.9–1.4 seconds of real time in BASIC (measured on the timed
core, Section 13), so a level's 202-second timer allows roughly 150–220
actions.

In combat the keys change meaning: → advance, ↓ retreat, Z ready,
X counter-thrust (parry), C thrust (Section 7).

## 3. The maze

### 3.1 The grid

The level is the integer array `Z%(12,12)`, indexed `Z%(x, y)`. Each value
is a tile:

| Z% | Meaning |
|---|---|
| 0 | wall |
| 1 | open, not yet seen (also the permanent border: x or y = 0 or 12) |
| 2 | open and seen (shown on the map) |
| 3 | key |
| 4 | exit |

Tiles with both coordinates even, in 2–10, are **cells**: a 5×5 grid of
rooms. A tile with one odd and one even coordinate is the wall between two
cells, or the corridor after it has been knocked out. Tiles with both
coordinates odd are always wall (pillars), and so are x = 1, x = 11,
y = 1 and y = 11. The border ring at index 0 and 12 is set to 1 once at
startup [140], so the generator treats the outside as "already carved"
and never digs into it. Nothing can ever reach it, because x = 1, x = 11,
y = 1 and y = 11 are solid.

Fixed positions:
- **Start:** (10, 10), the bottom-right cell, facing north.
- **Exit:** (2, 2), the top-left cell.
- **Keys (level 5 and up):** (10, 2), top right, and (2, 10), bottom left
  [10120].

### 3.2 The generator

This is a **hunt-and-kill** maze (often described as depth-first), with
one twist. It carves a random walk from cell (4, 6) until the walk is
stuck. It then scans the cells row by row from the top left for a carved
cell that still has an uncarved neighbour, and walks again from there.
**The twist [10090]: after every carve, with probability ≈ 0.2
(`RND(1)>.8`), the walk is abandoned and the scan restarts from the top
left, even if the walk could go on.** That cuts long corridors short and
makes branches start near the top-left corner more often, which is near
the exit. The result is always a perfect maze: all 25 cells connected by
exactly 24 openings, with no loops (blasting walls can add loops later).

The C (`src/core/maze.c`) is a statement-for-statement translation with
timing hooks, so here it is as plain Python. Given the same `RND`
sequence, it produces exactly the same mazes and monster positions as the
C, and so as the original. This was checked on 3,000 random seeds and
levels.

```python
DX = [0, 1, 0, -1]          # F: 0 north, 1 east, 2 south, 3 west
DY = [-1, 0, 1, 0]
WALL, OPEN, SEEN, KEY, EXIT = 0, 1, 2, 3, 4

def make_level(z, lv, rnd, s):
    """z: 13x13 array z[x][y]; its border (index 0 and 12) is OPEN from line 140
    and never changes. s: the carving flag S, carried over from the previous
    level (BASIC never resets it). Returns the new s."""
    for i in range(1, 12):                       # 10000: clear the inside
        for j in range(1, 12):
            z[i][j] = WALL
    if lv == 15:
        return fixed_level_15(z), s

    px, py = 4, 6                                # 10010: start carving at (4,6)
    z[px][py] = OPEN
    state = "check"
    while True:
        if state == "check":                     # 10020: any uncarved neighbour?
            if (z[px-2][py] + z[px+2][py] + z[px][py-2] + z[px][py+2]) < 4:
                state = "carve"
            else:
                state = "restart"
        if state == "restart":                   # 10030: after a carve, rescan
            if s == 1:                           #        from the top left
                px, py, s = 0, 2, 0
            state = "scan"
        if state == "scan":                      # 10040-10060: next cell, row by row
            px += 2
            if px > 10:
                px, py = 2, py + 2
                if py > 10:
                    return s                     # every cell is carved: done
            state = "check" if z[px][py] == OPEN else "scan"
            continue
        if state == "carve":                     # 10070-10080
            while True:
                f = int(rnd() * 4)               # random direction, retried
                if z[px + 2*DX[f]][py + 2*DY[f]] != OPEN:
                    break
            z[px + DX[f]][py + DY[f]] = OPEN     # knock out the wall between
            px, py = px + 2*DX[f], py + 2*DY[f]
            z[px][py] = OPEN
            s = 1
            state = "restart" if rnd() > 0.8 else "check"   # 10090: the quirk

def fixed_level_15(z):                           # 11000-11010
    for i in range(2, 11):
        for j in range(2, 11, 2):
            z[i][j] = OPEN                       # five full-width corridors
    for (x, y) in [(2, 5), (2, 9), (10, 3), (10, 7)]:
        z[x][y] = OPEN                           # joined alternately at the ends

def place_monsters(lv, ct, rnd):                 # 63000-63040
    mons = []
    for i in range(ct + 1):
        mx = int(rnd() * 4) * 2 + 2
        my = int(rnd() * 4) * 2 + 2
        if (mx, my) == (2, 2):
            mx = 4
        mons.append([mx, my])
    return mons
```

Details that matter for an exact port:
- The scan only restarts if `S` is 1, meaning something was carved since
  the last restart [10030]. Otherwise it carries on from where it was.
- `S` is the same BASIC variable the 3D view uses as scratch [20006,
  50000–50004]. A new level's maze therefore depends on what the last view
  redraw of the previous level left in `S` (0 or 1). The very first game
  after power-on starts with S = 0.
- Every RND call is part of the single shared sequence (Section 10). The
  direction retry in 10070 consumes calls too.
- After the maze come the monsters (Section 6.1). Then, in this order, the
  start cell becomes 2 (seen) and the exit becomes 4 [10140]. On levels 5
  and up the two keys were already placed as 3 [10120].

### 3.3 Level 15

Level 15 skips the generator and uses a fixed layout [11000–11020]. All
five rows of cells are open from x = 2 to 10, joined alternately at the
ends:

```
y=2   E . . . . . . . .     E exit (2,2)
y=3                   |     (10,3)
y=4   . . . . . . . . .
y=5   |                     (2,5)
y=6   . . . . . . . . .
y=7                   |     (10,7)
y=8   . . . . . . . . .
y=9   |                     (2,9)
y=10  . . . . . . . . S     S start (10,10)
      x=2             x=10
```

It is one long zig-zag with no choices: it visits all 25 cells, 48 steps
from start to exit. It is
played in the 3D view only, with no compass and no spells, against nine
monsters that never move (Section 4).

## 4. Levels

`CT = INT((LV+1)/2)` [20100] drives most of the difficulty. All of these
change with the level:

| Level | Monsters (CT+1) | Map walls | You on map | Monsters on map / moving | Compass | Keys needed | Spells | Monster types | Combat round | Level song | Rank |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | 2 | yes | yes | yes / yes | yes | 0 | 3 | Gremlin | 1.01 s | 1 | Qwimby |
| 2 | 2 | yes | yes | yes / yes | yes | 0 | 3 | Gremlin | 1.01 s | 2 | Qwimby |
| 3 | 3 | yes | yes | yes / yes | yes | 0 | 3 | +Orb | 0.86 s | 3 | Qwimby |
| 4 | 3 | yes | yes | yes / yes | yes | 0 | 3 | +Orb | 0.86 s | 4 | Corporal |
| 5 | 4 | yes | yes | yes / yes | yes | 1 of 2 | 3 | +Demon | 0.71 s | 1 | Corporal |
| 6 | 4 | yes | yes | yes / yes | yes | 1 of 2 | 3 | +Demon | 0.71 s | 2 | Corporal |
| 7 | 5 | – | yes | yes / yes | yes | 1 of 2 | 3 | +Phantom | 0.56 s | 3 | Cadet |
| 8 | 5 | – | yes | yes / yes | yes | 1 of 2 | 3 | +Phantom | 0.56 s | 4 | Cadet |
| 9 | 6 | – | yes | – / – | yes | 1 of 2 | 3 | all 5 | 0.41 s | 1 | Cadet |
| 10 | 6 | – | yes | – / – | yes | 1 of 2 | 3 | all 5 | 0.41 s | 2 | Captain |
| 11 | 7 | – | – | – / – | yes | 1 of 2 | 3 | all 5 | 0.26 s | 3 | Captain |
| 12 | 7 | – | – | – / – | – | 1 of 2 | 3 | all 5 | 0.26 s | 4 | Captain |
| 13 | 8 | – | – | – / – | – | 2 of 2 | 3 | all 5 | 0.26 s | 1 | Colonel |
| 14 | 8 | – | – | – / – | – | 2 of 2 | 3 | all 5 | 0.26 s | 2 | Colonel |
| 15 | 9 | – | – | – / – | – | 0 (fixed maze) | 0 | all 5 | 0.26 s | 3 | Colonel |

Notes:
- **Map walls (fog of war)** are drawn on levels 1–6 [10103]. On levels
  7–10 the map area is blank but still shows your marker, the exit, the
  keys and (7–8) the moving monsters. That makes it a radar.
- On **levels 11 and up** your marker is gone [10140, 40000], but the exit
  and key symbols are still printed at their map positions [10110, 10120].
  The blank map area keeps them as fixed landmarks. A key you pick up is
  erased [40004].
- **Monsters move** only on levels 1–8. From level 9 they stay where they
  were placed, and you only fight one by stepping onto it [3140].
- **Compass** (NORTH/EAST/SOUTH/WEST) is printed on levels 1–11 [20002].
  The "ENTERING LEVEL" screen blanks it, so it simply disappears from
  level 12. Level 13 clears it again on every redraw [20001], which is
  redundant.
- **Keys:** `DD` counts keys still needed [10130]. It is −1 on levels 1–4
  and 15, 0 on 5–12 and 1 on 13–14. Each key picked up lowers it by one
  [40004]. The exit only works when `DD < 0` [20000]. Standing on a locked
  exit does nothing.
- **Spells:** 3 per level, shared by Blast, Teleport and Sleep, and reset
  every level. Level 15 has none [11020]. (One online write-up says Blast
  can be cast only three times per game; the BASIC has no such limit.)
- **Monster types** are chosen per fight, not per monster (Section 7.1).
- **Combat round** is the measured real time per combat loop iteration,
  set by the delay `FOR Z=1 TO 900-CT*150` [51175]. From level 11 the
  limit is 0 or less, and a BASIC `FOR` loop still runs once, so combat
  stops speeding up.
- **Level song** is `FL = ((LV−1) MOD 4) + 1` [20100] (Section 11).
- **Rank** is `INT((LV−1)/3)` into QWIMBY, CORPORAL, CADET, CAPTAIN,
  COLONEL. QUESTOR is the title given on winning [8051].
- Lives carry over between levels (Section 9). The timer resets to 101
  each level [10140].

## 5. Map, fog and the 3D view

**The 3D view** [20000–20070, 50000–50230] looks up to two tiles ahead,
one cell. For each distance DI = 0, 1, 2:
1. If the tile straight ahead at DI is a wall, draw a front wall (big at
   DI = 1, small at DI = 2) and stop.
2. Otherwise draw the left and right side tiles at that distance, as wall
   or as an opening.

There are twelve side pictures (distance × left/right × wall/open) and
two front walls. Each picture is a `PRINT` of cursor moves and reverse
characters: walls in cyan, openings in blue.

If the front wall is at DI = 1, flag `SW` is set [50221], and RETURN then
refuses to step [30010]. Movement has no other collision check: the
"wall ahead" test lives in the drawing code.

**Fog of war:** every open tile the view looks at (straight ahead or to
the sides) that is still 1 becomes 2. On levels 1–6 it is erased from
the red map block [20006, 50000]. The map therefore reveals what you have
seen, not where you have been. Keys, the exit and already-seen tiles are
treated as open for drawing [50004] and are not overwritten.

**Your marker** (blue ○) is redrawn after each step [40000–40003]. The
old position is restored to a space, or to the exit symbol if you were
standing on the exit [40001].

## 6. Monsters

### 6.1 Placement

At the start of each level, CT+1 monsters are placed [63000–63040], each
at `x = INT(RND*4)*2+2`, `y = INT(RND*4)*2+2`. That is cells 2–8 in each
direction, never column or row 10. A monster that lands on the exit cell
(2, 2) is moved to (4, 2). Several monsters can share a cell. Monsters
never start on a key or on the start cell, and on levels 1–8 they are
drawn as red ╳.

### 6.2 Movement (levels 1–8)

After each of your turn-costing actions, unless Sleep is active, every
living monster in order does this [3101–3198]:

```python
for m in monsters:
    if not m.alive: continue
    sx, sy = sign(X - m.x), sign(Y - m.y)
    if sx == 0 and sy == 0:
        fight(m); continue                      # you walked onto it
    moved = False
    if sx != 0 and z[m.x + sx][m.y] in (1, 2):  # horizontal first
        m.x += sx; moved = True
    elif sy != 0 and z[m.x][m.y + sy] in (1, 2):
        m.y += sy                               # else vertical
    if lv > 8: continue                         # (move is discarded)
    redraw(m)
    if (m.x, m.y) == (X, Y): fight(m)           # it walked onto you
```

So:
- Monsters move **one tile per turn**, the same speed as you. Turning
  costs you a turn too.
- They chase greedily, with no path-finding: closing the horizontal gap
  first, then the vertical. They get stuck behind walls, which is the
  main way to dodge them.
- They walk only on open tiles (1 or 2). **Keys and the exit (3 and 4)
  block them like walls**, so a key or the exit can seal a corridor
  against them.
- A fight starts when you step onto a monster, or a monster steps onto
  you. Several monsters can reach you in the same turn, and then you
  fight them one after the other.
- From level 9 the new position is computed but never stored [3140], so
  they never move.

### 6.3 Sleep

While Sleep is active, the whole monster loop is skipped [3100]: no
moves, and also **no fights**. You can walk straight through sleeping
monsters (Section 8.3).

## 7. Combat

Combat is a side-view duel [51000–51220]. It is the only part of the game
where reaction time matters. The interrupt keeps playing the combat song.
**The level timer is frozen**: `POKE TM,HT` every round [51050].

### 7.1 Setup

```
XP = 2      your column            PP = 1   your pose: 0 ready, 1 counter-thrust (parry), 2 thrust
XM = 18     monster column         MP = 0   monster pose: 1 = attack frame
MT = INT(RND*CT+2)*2-1, re-rolled while MT > 11      monster picture pair MT$(MT), MT$(MT+1)
```

`MT` picks the monster type, uniformly among those allowed: Gremlin only
on levels 1–2, then Floating Orb (3+), Dancing Demon (5+), Phantom (7+),
Purple Slime (9+). From level 11 the formula can exceed 11, and the
re-roll keeps the choice uniform over all five. **The type is cosmetic:**
every monster fights by exactly the same rules. Difficulty comes only
from the round speed (Section 4).

### 7.2 One round

Python, line for line:

```python
def combat_round(key):                 # key: one GET per round, or None
    global XP, XM, PP, MP
    D = XM - XP - 6                    # 51010: distance
    if PP == 2: D -= 1                 #        a thrust reaches one further
    if D < 0 and MP == 1: return "you die"            # 51020 (MP from LAST round)
    if D == 3 and PP == 2: return "monster dies"      # 51030
    MP = 1 if rnd() * 9 > D else 0                    # 51040: attack frame
    if key == RIGHT and XP < 13: XP += 1              # 51060 advance (pose -> 1)
    if key == DOWN and XP > 2:   XP -= 1              # 51070 retreat (pose -> 1)
    if key in (RIGHT, DOWN, "X"): PP = 1              # 51090 counter-thrust
    if key == "C": PP = 2                             # 51080 thrust
    if key == "Z": PP = 0                             # 51100 ready
    XM -= 1                                           # 51110 monster advances
    if D < 2  and PP == 0 and XM < 18: XM += 2        #   ready, very close: pushed back
    if 1 < D < 4 and PP == 1 and XM < 18: XM += 2     # 51120 parry at 2-3: pushed back
    if D == 4 and PP == 2 and XM < 18: XM += 2        # 51130 thrust at 4: pushed back
    draw(); delay(900 - CT*150)                       # 51150-51175
```

`D` is computed with the pose of the previous round but compared with the
new pose in the push-back lines. A push-back is net +1 for the monster
(−1 then +2).

### 7.3 What it means

Brute-forcing every reachable state (278 combinations of the two columns
and your pose, with all six inputs from each) gives these rules:

- **The only way to kill:** the monster dies at the start of a round when
  you are thrusting and `XM − XP = 10`. You can only get there by
  **pressing C in a round when `XM − XP = 11` while not already
  thrusting**. If you are already thrusting at gap 11, D is 4 and the
  monster is pushed back instead. (There is one edge case at the right
  border, XM = 19.)
- **Doing nothing is safe.** You start in parry pose. The monster comes
  in and then bounces between distance 3 and 4 forever. Its attack frame
  flickers, but it can't hurt you while D ≥ 0. With the timer frozen, you
  could stand there all day.
- **Holding Z** (ready) lets it closer, bouncing between D = 1 and 2, but
  still safe.
- **Holding C from the start** bounces it at gap 11/12 and never kills,
  because a held thrust always gets the push-back at gap 11.
- **Thrusting too late** (gap 9 or less) is the classic way to die. The
  monster is not pushed back, D goes negative within a few rounds, and
  `RND*9 > D` is then always true. One round of "attack frame" while
  overlapping and you are dead.
- **Advancing (→) from very close** (D = 0 or 1) also gets you killed:
  no push-back, and the gap shrinks by 2.

The monster's attack-frame chance each round is `(9 − D)/9`: none at
D ≥ 9, 5/9 at D = 4, certain at D ≤ 0. It is harmless unless the next
round starts with D < 0.

**Practical technique:** the monster starts 16 columns away and closes one
column per round. Press C once, in the round that shows the monster
**exactly 11 columns ahead of you** (roughly when its front edge reaches
the tip of your sword). The kill comes one round later. That is the
sixth round on the approach: about 5 seconds into a fight on level 1, but
only 1.3 seconds on level 11 and up. The game reads one key per round,
and the keyboard buffer holds a single key, so the press must land
between two GETs: a window of one round (1.0 s down to 0.26 s).

If you miss and end up in the parry standoff at the left edge, you can't
retreat (XP is already 2). The shortest safe recovery is → (advance;
the push-back keeps the gap), then ↓ (retreat, gap becomes 11), then C,
pressed on three consecutive rounds, starting when the monster is at its
closest.

### 7.4 Outcomes

- **Monster dies:** "IT'S DEAD!", then a short pause and the rankings are
  redrawn [51200–51210]. The monster is removed (`MX(J)=0`).
- **You die** [5010–5013]: you lose a life, a ○ is removed from row 11,
  and the message is "YOU'VE DIED GNCE" (sic) or "YOU'VE DIED TWICE".
  **The monster is removed as well** [51210]: dying clears the way. On the
  third death the game is over (Section 9).
- After combat the level song comes back. If another monster is on your
  tile, that fight follows straight away.

## 8. Spells

Three per level, shared, keys B, T and S [30039–30061]. With none left,
the key wastes a turn.

### 8.1 Blast (B)

```python
if key == "B":
    if X % 2 == 0 and Y % 2 == 0 and 1 < A < 11 and 1 < B < 11:   # 30040
        z[A][B] = OPEN; spells -= 1     # noise 180, screen shake, volume 8 -> 0
    else:
        spells -= 1                     # 30045: wasted, no effect
    end_turn()                          # monsters move
```

`A, B` are not computed by the spell. They are **whatever tile the 3D
view looked at last**:
- With a wall directly ahead, that is the wall, which is the intended
  use: it opens.
- With **no** wall directly ahead, the view ran on to distance 2 and
  ended on the **right-hand** side tile there. Blast then opens the wall
  to the right of the cell in front of you, if it is one.
- You must stand in a **cell** (both coordinates even). On a corridor
  tile, the spell is used up for nothing.
- **The outer walls can't be blasted** (A or B = 1 or 11): the spell is
  wasted.

Effect: noise voice 180 with the screen jittering vertically (36865
toggled between 27 and 25) while the volume ramps from 8 down to 0
[30090]. Blasting can add loops to the otherwise loop-free maze.

### 8.2 Teleport (T)

```python
X = INT(RND*3)*2 + 4        # 4, 6 or 8
Y = INT(RND*5)*2 + 2        # 2, 4, 6, 8 or 10
```

[30050] One of 15 cells, uniformly. Never column 2 or 10, so **never onto
the exit or a key**, and not back onto the start cell. Your facing is
kept. The destination is marked seen, the map marker moves, and the turn
ends, so monsters move. If a monster is on the destination, the fight
starts immediately (unless Sleep is active).

### 8.3 Sleep (S)

```python
SS = 3; spells -= 1
if FL != 7: HF = FL        # remember the level song
FL = 7                     # the lullaby
```

[30060–30061] **Casting Sleep does not cost a turn.** For the next 3
turn-costing actions, the monster loop is skipped entirely [3100]:
monsters neither move nor fight, so you can walk through them. On the
4th action monsters act again, and if you are then standing on one, you
fight. The level song comes back at the redraw after that. Casting again while asleep resets the
count to 3, and the saved song is kept.

## 9. Time, lives, ranks, winning and losing

- **Timer:** BASIC pokes 101 into `TM` ($3FE7) at the start of each
  level. The interrupt counts it down once every 120 jiffies, so a level
  lasts 101 × 2 s ≈ **202 seconds** (3 min 22 s). It is displayed as 3
  digits at row 10. It is frozen during combat and stopped (`POKE TM,0`)
  between levels. **When it reaches 0 the whole game is over**
  ("TIME … YOU LOSE, CADET" [5000]), however many lives you have left.
- **Lives:** 3 (`P=3`), shown as ○○○ on row 11. Only combat kills you.
  You can die twice; the third death ends the game. Lives are not
  restored between levels.
- **Losing:** "YOU LOSE, CADET" is hard-coded whatever your rank [5020].
  The title banner shows, then `RUN 2` starts a new game at level 1.
- **Winning:** reach the exit of level 15 [20090 → 8000]:
  1. The screen flashes 10 times, faster and faster. It swaps the colours
     and points the character generator at RAM $1800 (`POKE 36869,110`),
     so the screen briefly shows the BASIC program's own bytes as
     garbage glyphs.
  2. The screen shrinks to zero columns and the march plays.
  3. "YOU HAVE GAINED YOUR FREEDOM AND TRULY EARNED THE TITLE QUESTOR"
     appears and the screen grows back.
  4. A long pause, then `RUN 2`: a new game starts at level 1.
- **Score:** there is none. Rank is just the level.

## 10. Randomness

There is one random sequence: `RND(1)`, never seeded. Commodore BASIC
loads a fixed seed at power-on (80 4F C7 52 58), so **from a cold boot
the first maze is always the same**. `RUN 2` keeps the RNG state, so later
games differ.

RND is called by:
- the maze (direction choices and the 20% restart);
- monster placement (2 per monster);
- teleport (2);
- combat: one call for the type, plus one per round (the attack frame).

Because combat draws one number per round, and the number of rounds
depends on how fast you press keys, **your timing in one fight changes
every maze and every fight after it.** That is why the tests replay
input per GET, not per frame (`docs/PLAN.md` Section 6).

## 11. Music and sound

### 11.1 The player

The music is played by the interrupt routine at $3F03, 60 times a second,
independently of BASIC. BASIC only picks the song by poking `PF` ($3F61).

Each song is **one** byte stream of (duration, register value) pairs,
shared by three voices. Every jiffy, voices $900C (soprano), $900B (alto)
and $900A (bass), in that order, take the next pair from the stream if
their own note has run out.
- A note sounds for `duration` jiffies, then the voice is silenced for
  one jiffy. That makes everything slightly detached.
- A register value with bit 7 clear is a rest.
- Duration 0 ends the song, which then restarts from the top.
- Changing `PF` silences all voices and starts the new song.
- The player never touches the noise voice or the volume. The game plays
  at volume 4 of 15.

Because the voices share one stream, they can only be separated by
running the player. `tools/extract_music.py` does that, writing per-song
MIDI files, note lists and register-write lists, and
`tools/render_music.mjs` renders those through the web build's VIC sound
model to WAV. The pitch table is about 0.1–0.5 semitone sharp, and the
VIC's coarse dividers put some notes between semitones. For example, the
soprano's $E3 is meant as C♯5 but sits halfway to D5.

### 11.2 The songs

| PF | Data | Length | Played | Piece |
|---|---|---|---|---|
| 1 | $3400 | 42.7 s | Levels 1, 5, 9, 13 | **Saint-Saëns, *Danse macabre*, Op. 40 (1874)**: the waltz theme (flute in the original), transposed to E minor, with the E–B open fifths in the bass and the chromatic accompaniment figure |
| 2 | $36A0 | 23.0 s | Levels 2, 6, 10, 14 | **Saint-Saëns, *Danse macabre***: the second theme (the solo violin's descending chromatic waltz), in C minor |
| 3 | $37D4 | 16.0 s | Levels 3, 7, 11, 15 | *Not identified.* A minuet-like piece in C minor, 3/4, three voices, whose first strain ends in E♭ major. Opening melody: G – E♭' D' C' B C' – G A♭ – B D F A♭ G F – E♭ D E♭ C |
| 4 | $3852 | 25.6 s | Levels 4, 8, 12 | *Not identified.* A minor, running sixteenths in the soprano (E F♯ G♯ A B C D E – F♯ E D F♯ E – D C B D C – B A G♯ B A) over an alto alternating with a pedal E. Baroque in style |
| 5 | $3AD2 | 9.6 s | Game start, game over, victory | ***March in D major*, BWV Anh. 122**, from the 1725 Notebook for Anna Magdalena Bach (usually attributed to C. P. E. Bach) |
| 6 | $3BE0 | 16.0 s | Combat | **Schumann, *Knecht Ruprecht*, *Album für die Jugend* Op. 68 No. 12 (1848)**, A minor |
| 7 | $3DB0 | 8.0 s | Sleep spell | **Brahms, *Wiegenlied* ("Lullaby"), Op. 49 No. 4 (1868)**, C major |

Level changes switch straight to the new level's song at the "ENTERING
LEVEL" screen.

How the pieces were identified:
- Song 6's bass matches the Mutopia Project's score of *Knecht Ruprecht*
  for 40 consecutive intervals, and its alto for 15.
- Song 7 matches a MIDI of the Brahms Lullaby for 12 consecutive
  intervals: the whole phrase "E E G, E E G, E G C' B A A G".
- Song 5 matches mfiles' score of the Notebook March note for note over
  the first 40 notes, its C♯s being the off-pitch $E3 described above.
- Song 2 matches a *Danse macabre* MIDI for 27 consecutive intervals.
- Song 1 is the *Danse macabre* main theme. Transposed to G minor it reads
  D D D B♭ B♭ D C♯ A A C♯ C♯, then the same a fourth higher.

The CRPG Addict's 2014 review of the game names *Danse macabre*, "Bach's
March in D Major" and, during combat, Schumann's "Knecht Ruprecht", which
agrees with all of this.

Songs 3 and 4 didn't match anything in the Mutopia Project's Bach
keyboard works (inventions, sinfonias, French and English suites,
partitas, little preludes, Goldberg variations, the Anna Magdalena
pieces). Nor did they match its Schumann Op. 68 selection, about 320
mfiles pieces, or about 200 bitmidi classical files (including Gounod's
*Funeral March of a Marionette*, which song 2 resembles in rhythm but
isn't). Given the composer's other choices (a children's piano album,
Anna Magdalena's notebook), they are probably also teaching pieces, or
his own.

### 11.3 Sound effects

Sound effects come from BASIC, not the interrupt:
- **Step:** volume 8, noise 200, then off and volume back to 4, a few
  statements later [30070, 30100]. It plays on every RETURN, including
  bumping into a wall. Its length depends on BASIC speed.
- **Blast:** noise 180 with the vertical screen shake and a volume ramp
  from 8 to 0 [30090].
- **Victory:** the screen flashes and the screen size animates [8000–8060],
  over song 5.

**The exit's colour:** every 8 jiffies the interrupt writes 8–15 to the
exit's colour cell ($9422). Bit 3 puts the cell in multicolour mode with
character colour 0–7, so the exit tile shimmers.

## 12. Quirks and bugs

These are kept exactly in the port:
- **Blast's target** is the last tile the 3D view looked at (8.1). It can
  open the wall to the right of the next cell, and it wastes the spell
  off-cell or against the outer wall.
- **The fog-of-war bug** [3150]: when a monster moves on levels 1–6, the
  game decides how to repaint the square it left by testing the square it
  moved **to**. A monster stepping from a seen corridor into an unseen
  one paints the old square red again (un-exploring it). One stepping the
  other way blanks an unseen square, which can reveal a corridor you
  haven't looked at.
- **Dying in combat also kills the monster** [5010 → 51210].
- **Spell keys with no spells left still cost a turn**; Sleep with spells
  doesn't.
- **"YOU'VE DIED GNCE"** (sic), and **"YOU LOSE, CADET"** whatever your
  rank.
- **The maze depends on `S`** left over from the 3D view (3.2).
- **The combat name centring** `INT(21-LEN(MN$(M)))/2` has misplaced
  parentheses [51004]. It does no harm, because `LEFT$` truncates.
- **No collision check for walking:** the wall test is a side effect of
  drawing the 3D view (`SW`, Section 5).
- **Teleport** never reaches columns 2 or 10. **Monsters** never start in
  column or row 10.
- **The timer is frozen in combat**, so a parry standoff can last
  forever.

## 13. How this was checked

- **Maze and monster placement:** the Python in 3.2 against
  `build/maze_check` (the C generator, itself identical to VICE on 225
  seeds): 3,000 random seeds and levels, identical.
- **Combat rules (7.3):** exhaustive search over the combat state machine
  above, which is a direct transcription of lines 51010–51130. The C
  version of the same lines is checked against VICE in the whole-game
  logic tests.
- **Round and action times:** the timed C core (within 0.1% of VICE) on
  three recorded bot games through all 15 levels: 1.006, 0.858, 0.707,
  0.557, 0.407 and 0.258 seconds per combat round by level pair, and
  0.9–1.4 seconds per move or turn.
- **Screens:** VICE dumps from the logic tests (`build/logic/*.vice.json`).
- **Music:** the player model is identical to DRASH1's routine in py65,
  register write for register write (`make test-music`). The extracted
  songs come from that model.

Tools: `make music` writes `play/music/song1–7` as `.mid`, `.wav`,
`.notes.txt` and `.writes.json`. It needs `orig/`. The output contains
the game's music, so `play/` is git-ignored and never committed.
