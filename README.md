# Escape from Mt. Drash: WebAssembly port (personal build)

A reimplementation of *Ultima: Escape from Mt. Drash* (VIC-20, Sierra On-Line 1983,
Keith Zabalaoui), translated from the original BASIC and checked against the
original running in VICE. Personal use only; see `docs/PLAN.md` Section 7.1.

## Layout

| Path | Content |
|---|---|
| `docs/PLAN.md` | Plan, findings, decisions |
| `src/core/` | Game core in C11 (no browser APIs) |
| `harness/` | VICE automation: binary-monitor client, state dumps |
| `tools/` | D64 extractor, BASIC detokenizer, 6502 disassembler, PRG unpacker, ROM oracle |
| `tests/` | Float-model fuzzing against the ROM; level generator against VICE |
| `orig/` | **Not committed.** Your own copy of the game and the VIC-20 ROMs |
| `build/` | **Not committed.** Build output and golden dumps from VICE |

## Setup

Required in `orig/`:
- `Escape_from_Mount_Drash.d64` (and optionally the `.prg`)
- `rom/basic-901486-01.bin`, `rom/kernal.901486-06.bin` (from the VICE source
  tarball's `data/VIC20/`)

Tools: a C compiler, Python 3, VICE 3.x (`xvic`) with VIC-20 ROMs installed,
`xvfb-run` for headless runs, Emscripten (later, for the web build).

```bash
make venv
```

```bash
make test
```

## Status

- Float model (`src/core/cbmfloat.c`): matches the BASIC ROM bit for bit in
  1.12 million random cases across 14 routines (add, subtract, multiply,
  divide, compare, INT, RND, rounding, int conversion).
- Level generator (`src/core/maze.c`, BASIC lines 10000–10095 and 63000–63040):
  identical to the original in VICE for the cold-boot seed and 224 random
  seeds (maze, monster positions, and the RND seed afterwards).
