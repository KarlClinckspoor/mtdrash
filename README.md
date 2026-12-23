# Escape from Mt. Drash: WebAssembly port

A reimplementation of *Ultima: Escape from Mt. Drash* (VIC-20, Sierra On-Line 1983,
Keith Zabalaoui), translated from the original BASIC and checked against the
original running in VICE. An unofficial fan project, not affiliated with or
endorsed by the rights holders; see `docs/PLAN.md` Section 7.1.

## Layout

| Path | Content |
|---|---|
| `docs/PLAN.md` | Plan, findings, decisions |
| `docs/MECHANICS.md` | How the game works: maze, monsters, combat, spells, music |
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

## Tests

```bash
make test
```
Fast checks of the models against the ROMs in py65: float routines, screen
editor, music/countdown/exit colour, keyboard repeat. About 2 minutes.

```bash
make test-vice
```
Against the original running in VICE: maze generator (224 seeds), whole
games (one scripted key per GET; random play and bot games through all 15
levels), and timing. Needs `make bot-games` once. About 30 minutes.

```bash
make test-web
```
The web build in headless Chromium (needs Emscripten on the PATH:
`source /opt/emsdk/emsdk_env.sh`).

## Publishing

```bash
make publish
```
Builds the page and copies it to `site/index.html`. Commit that file to `main`
and `.github/workflows/pages.yml` deploys it to GitHub Pages (Settings →
Pages → Source must be "GitHub Actions").

## Status

- Phase 4 (game core) is complete: the whole BASIC program, the screen
  editor, the interrupt routine (music, countdown, exit colour) and the
  keyboard are modelled and verified as described in `docs/PLAN.md`
  Section 4. Games played in VICE and in the C core give identical screens,
  colours, RNG state and variables at every checkpoint, and the timed core
  stays within 0.1% of the original over 28-minute bot games (0.4% for
  random play).
- Phase 5 (web front end) is complete: `make web` builds
  `build/web/drash.html`, a single 98 KB file that plays the game in a
  browser, offline, with keyboard or touch controls. Open it from disk, or
  run `make serve` and open http://localhost:8020/drash.html. It
  contains the game data.
- Debug mode: Settings → Recorded games replays the games used by the VICE
  tests, with speed control, level skipping and a status bar.
- `make music` extracts the seven songs to `play/music` (MIDI, WAV, note
  lists); see `docs/MECHANICS.md` Section 11 for what they are.
