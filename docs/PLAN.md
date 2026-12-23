# Escape from Mt. Drash: Decompilation and WebAssembly Port Plan (rev. 2)

Revision 2 (2026-11-26) folds in what the source files show and what online sources added. Section 9 lists what changed from revision 1. The owner's decisions are recorded in Section 7.1.

## 1. Goal

Reimplement *Ultima: Escape from Mt. Drash* (VIC-20, Sierra On-Line 1983, Keith Zabalaoui) as a faithful port that runs in a web browser through WebAssembly. The port is written from a decompilation of the original code. It does not wrap a VIC-20 emulator.

Success criteria:
- Same rules, same maze generator (levels 1–14 are random, level 15 is fixed), same timing feel, same music and sound effects.
- Given the same RNG state and the same keys on the same jiffies, the port produces the same screen memory as the original in VICE.
- Runs in current Chrome and Firefox, desktop and mobile. Touch-first on touch devices; the keyboard always works.
- Originally for personal use only; published since 2026-12-23 (Section 7.1).
- Verified against the original running in VICE (NTSC, 8K expansion). The 2003 PC port is not a reference, because it changes the rules (Section 2.4).

## 2. Source material and findings

### 2.1 Files

| Item | Source | Notes |
|---|---|---|
| `Escape_from_Mount_Drash.d64.gz` | Zimmers.net | Disk name `MT DRASH.D64`. The loader says `CONVERTED TO DISK IN 2002`. |
| `Escape_from_Mount_Drash.prg` | Zimmers.net | Packed one-file version, `SYS 4621` ($120D). **Unpacked, it is byte-identical to `DRASH1` and `DRASH2` from the D64** (checked by running the decruncher in py65). |
| PC port, `mtdrash.zip` (2003) | peroxide.dk/drash/mtdrash.zip | Kasper Fauerby. **GPLv2 C++ source included.** See 2.4. |
| Original manual sheet | `card-inside.jpg` in the PC port zip; goodolddays.net | Controls and rules. |

Provenance: the original shipped on **cassette** in the US (so NTSC) in 1983, needing 8K or 16K expansion. About 3,000 copies were made. The first working copy surfaced online in 2000, from a garage-sale cassette (Digital Antiquarian, 2013). No TAP image of the original tape has been published. Both images in circulation come from that one dump and differ only in the 2002 disk loader. There is no independent second dump to compare against.

D64 contents:

| File | Load range | Content |
|---|---|---|
| `DRASH BOOT` | $1201–$1518 | BASIC loader: title screen, sets top of memory to $3400, types `LOAD`/`RUN` into the keyboard buffer to load the other two files. |
| `DRASH1` | $3400–$3FFF | Music data and machine code (2.3). |
| `DRASH2` | $1201–$2CF7 | The game: 179 lines of tokenized BASIC, `SYS16064` in line 0. |

### 2.2 The BASIC (`DRASH2`)

- **Lines 2–16 hold the combat graphics, not title art.** They are 13 `MT$` strings: 3 player poses (ready, counter-thrust, thrust) and 5 monsters × 2 frames (idle, attack). The title is in `DRASH BOOT`. The in-game banner is `Q$` (line 118).
- **Display:** everything is drawn with `PRINT` and cursor-control strings (home, cursor moves, reverse on/off, colors, `CHR$(141)`), plus a few direct POKEs to screen and color memory. Screen is at $1000, color memory at $9400 (the 8K-expansion layout).
- **VIC registers written by BASIC:** 36864 (horizontal origin), 36865 (vertical origin: screen shake for the B spell), 36866 (column count: the victory screen shrinks and grows), 36869 (character-set pointer: the victory flash points the character generator at $1800, so it draws BASIC program bytes as glyphs), 36877 (noise voice), 36878 (volume), 36879 (background and border; flashes at victory).
- **Keyboard settings:** `POKE649,1` (one-key buffer), `POKE650,128` (all keys repeat, set by the loader), `POKE198,0` (flush the buffer).
- **Controls:** RETURN moves forward. CRSR→ and CRSR↓ turn (both are unshifted keys on the VIC-20). X turns around. Spells: B (blast a wall), T (teleport), S (sleep monsters for 3 turns), 3 casts per level. Combat: CRSR→ and CRSR↓ step, Z = ready, X = counter-thrust, C = thrust.
- **Turn structure:** monsters move once per player action (line 3100, after each redraw). The key-wait loop (line 30000) only polls `GET` and the timer. **There is no once-per-second monster clock.**
- **Real-time parts:** the countdown timer (2.3), and the combat loop (lines 51010–51180). Combat runs one iteration per pass of BASIC plus a delay `FOR Z=1 TO 900-CT*150`, and reads at most one key per iteration. The PC port author describes the effect: the VIC "would only check for input once every second or so." This loop's speed sets combat difficulty.
- **Maze:** depth-first carving on an 11×11 cell grid in `Z%(12,12)` (lines 10000–10095), with a quirk: `IF RND(1)>.8` restarts the scan. Level 15 is a fixed layout (lines 11000–11020). The exit is at (2,2). The player starts at (10,10). The generator always produces a connected maze, so a "solvable" property test checks nothing. Compare mazes against VICE instead.
- **Level rules:** the map shows on levels 1–6. Monsters show on the map on levels 1–8. Levels 11 and up use only the 3D view. The compass shows below level 12. From level 5 two keys (♦, `Z%=3`) appear at (2,10) and (10,2): one is needed to open the exit on levels 5–12, both on levels 13–14. `CT=INT((LV+1)/2)`, and `FOR I=0 TO CT` places **CT+1 monsters** (two on level 1). From level 9 monsters never move (`IF LV>8 THEN 3200` skips the move and the save). Level music is `FL = ((LV-1) MOD 4) + 1`.
- **No score.** Rank is `INT((LV-1)/3)` into QWIMBY, CORPORAL, CADET, CAPTAIN, COLONEL, QUESTOR. Three lives (`P`). The game-over text is hard-coded as `YOU LOSE, CADET`.
- **RNG:** only `RND(1)`, never seeded. Commodore BASIC loads a fixed seed from ROM at power-on, so the original is **deterministic from a cold boot**. `RUN2` after game over keeps the RNG state. Combat calls `RND` once per loop iteration, so the sequence depends on input timing.
- **Quirks to keep:** the misplaced parentheses in line 51004 (centering the monster name), the text `YOU'VE DIED GNCE`, the teleport range `INT(RND(1)*3)*2+4`, `INT(RND(1)*5)*2+2`.

### 2.3 The machine code and data (`DRASH1`)

| Range | Content |
|---|---|
| $3400–$3E10 | **Music: 7 songs**, back to back (table below). No character set. The game uses the ROM character set. |
| $3E12–$3E1D | Leftover development stub (`LDA #$FB / LDX #$FF / LDY #$3F / JMP $FFD8`, a KERNAL SAVE). Unused. |
| $3E1E–$3EBF | Padding ($FD). |
| $3EC0 | `SYS16064`: install the IRQ handler at $3EF4 (saves the old vector in $3F01/$3F02). |
| $3EE4 | Restore the old IRQ vector. Never called from BASIC. |
| $3EF4 | IRQ handler: music player ($3F03), exit-tile color cycle ($3F8A), countdown timer ($3F9A), then the KERNAL IRQ at $EABF. |
| $3F61 / $3F62 | `PF`: song requested / song playing. Song pointer tables at $3F63 (low byte) and $3F73 (high byte). |
| $3FE7 / $3FE8 | `TM`: time remaining / jiffy prescaler (120). |
| $3FF2 | `SYS CS`: fill screen memory $1108–$11CD (rows 12–20, the combat area) with spaces. Color memory is not touched. |

About 110 instructions in total.

**Music player:** each song is one byte stream of (duration in jiffies, raw register value) pairs. The three voices ($900C, $900B, $900A, in that order) each take the next pair when their counter runs out. A note is followed by one jiffy of silence (the register is zeroed when the counter reaches 0). A duration of 0 ends the song, which then loops. When `PF` changes, all three voices are silenced and the new song starts. The player never touches the noise voice or the volume.

| PF | Data | Notes | Loop length (approx.) | Used for |
|---|---|---|---|---|
| 0 | $3F83 | – | – | Silence |
| 1–4 | $3400, $36A0, $37D4, $3852 | 335, 153, 62, 319 | 43 s, 23 s, 16 s, 26 s | Level music, rotating |
| 5 | $3AD2 | 134 | 10 s | Title, between levels, game over |
| 6 | $3BE0 | 231 | 16 s | Combat |
| 7 | $3DB0 | 48 | 8 s | Sleep spell |

**Timer:** BASIC sets `TM` to 101 at the start of a level. The IRQ decrements it every 120 jiffies (about 2 s), so a level lasts about 200 s. The IRQ writes three digits, with leading-zero blanking, straight into screen memory at $10E3–$10E5. At 0, BASIC runs the time-out path (line 5000).

**Exit tile:** the IRQ writes values 8–15 to color memory $9422, stepping every 8 jiffies. Bit 3 switches that cell to multicolor mode, with character color 0–7. The auxiliary color is the high nibble of 36878, which BASIC sets to 0 together with the volume (`POKE36878,4` and `POKE L,8`).

**Sound effects come from BASIC, not the IRQ.** The step sound (line 30070) is volume 8 plus noise 200, switched off a few BASIC statements later. The blast effect (line 30090) is noise 180 with a volume ramp from 8 down to 0, combined with the vertical-origin shake. How long they last depends on BASIC speed.

### 2.4 The 2003 PC port

The download (peroxide.dk) contains C++/SDL source under GPLv2, three `.pet` files of the original PETSCII strings, a `vic20.fnt` font file dated 1998 (probably a dump of the Commodore character ROM), and a scan of the manual. The author annotated the same BASIC and machine code and wrote a PETSCII string interpreter that draws to a virtual VIC-20 screen. That is the same design proposed here.

It is restructured into frame-based C++, not a line-by-line translation, and differs from the BASIC in ways that change play:
- Combat reads input every frame. The author says this makes combat easier.
- `rand()%9 > distance` replaces `RND(1)*9 > D`. Truncating to an integer changes the odds of a monster attack: at D=3 they drop from 6/9 to 5/9.
- The counter-thrust push-back drops the `PP=1` condition from line 51120.
- Monster spawn uses `rand()%5` (BASIC: `RND*4`). Teleport Y uses `%6` (BASIC: `*5`), which can land on the border row.
- The exit gate gets a random color instead of the IRQ's color cycle. There is no music. `GNCE` is changed to `once`.
- It uses the C library `rand()`, so its mazes differ from the original's.

Use it to check the PETSCII interpreter's behavior and as a second reading of the BASIC. Don't use it as a reference. Copying its code would make this port GPLv2 (Section 7).

## 3. Architecture

### 3.1 Language and toolchain
- **Core: C11**, compiled to `.wasm`. Rust is an acceptable alternative; pick one in Phase 0 and don't mix.
- The core uses no browser APIs and needs no libc beyond memset and memcpy. Build it with Emscripten. Plain `clang --target=wasm32` plus a small JS loader would also work, but is no longer needed: emsdk can be cloned with git from the cloud container.
- **Core interface:**
  - `drash_init(rng_state[5])`: the 5-byte BASIC seed. Default is the power-on value.
  - `drash_key(code)` and `drash_key_up(code)`: key repeat and the one-key buffer are modeled inside the core.
  - `drash_tick()`: always 60 Hz (2.6).
  - `drash_screen()`: screen memory, color memory and VIC registers 36864–36879.
  - `drash_audio_events()`: timestamped writes to $900A–$900E.
- **Front end:** plain HTML, CSS and JS. Canvas renderer, WebAudio synth (AudioWorklet), keyboard and touch input.

### 3.2 Why not just run the original in a VIC-20 emulator
A native port gives clean preservation source, tunable timing and difficulty, touch controls and a small payload. An emulator is still the reference oracle (Section 6).

### 3.3 How the BASIC becomes C
- **Emulate the screen editor's `PRINT` handling** in the core: home, clear, cursor moves, reverse on/off, the 16 color codes, `CHR$(141)`, writes to the bottom-right cell without scrolling, and line linking where the game depends on it. All strings stay byte-identical to the BASIC. Translation is then mechanical, and the core's screen memory can be compared byte for byte with VICE.
- **Translate line by line into C with one label per BASIC line** and `goto`. This keeps the code diffable against the listing. Refactor only after the golden tests pass.
- **Blocking style with two yield points:** `wait_jiffies(n)` (each `FOR…NEXT` delay, and the time charged per BASIC line) and `get_key()`. In the browser the core yields through Emscripten Asyncify, or a hand-written coroutine in the plain-clang build. In native test builds the yield advances a virtual clock, so tests run fast and deterministically.
- **Copy Commodore BASIC's `RND` exactly**, including the 5-byte float multiply, add and byte swap. Other arithmetic in the game is on small integers, so ordinary C types are enough there. Check each case against the listing.

### 3.4 Rendering
- Cell-based renderer: screen code + color → glyph, nearest-neighbor scaling, VIC palette, border and background from 36879.
- Support VIC multicolor character mode (color memory bit 3, auxiliary color from 36878). The exit tile depends on it.
- Model 36864/36865 (screen position: the shake effect), 36866 (column count: the victory effect) and 36869 (the victory garbage flash). For the flash, use the same "program bytes as glyphs" look, generated from the port's own data, since the BASIC program bytes aren't available in the port.
- Fonts: the game uses the ROM character set. The build is personal, so it uses the VIC-20 character ROM that comes with VICE, converted at build time from `orig/`. Keep the font loader able to take a freely licensed PETSCII-compatible font, in case the build is ever shared.

### 3.5 Audio
- The music format is fully known (2.3). `tools/extract_music.py` extracts it from `orig/` into a C header at build time. The same goes for the BASIC strings (`tools/extract_strings.py`). The data is built into the binary, and nothing from `orig/` is committed.
- Model the VIC voices: 3 square voices an octave apart plus noise, with the real divider formula and the NTSC clock (1.0227 MHz). Take the formula from VICE's VIC sound code, not from equal temperament. Model the noise voice for the BASIC sound effects.
- The core emits register writes with jiffy timestamps. The AudioWorklet renders them.

### 3.6 Timing and randomness
- The IRQ (music, timer, exit color) runs at 60 Hz on both PAL and NTSC machines, because the KERNAL sets the VIA timer to $4289 cycles on NTSC and $4826 on PAL. Those timings are exact.
- BASIC speed must be measured. It sets combat difficulty, delay lengths and sound-effect lengths. Measure the cost of every line in VICE: BASIC keeps the current line number at $39/$3A, so a VICE checkpoint can log it together with the cycle count. That gives cycles per line, which become the `wait_jiffies` cost table. The combat loop matters most. Its cost depends on string lengths and screen positions, so measure it per monster type and distance.
- **NTSC is the reference** (US release; decided). A PAL option only changes the BASIC speed (CPU at 1.108 MHz instead of 1.023 MHz, about 8% faster) and the pitch. The tick rate stays at 60 Hz.

## 4. Phases

Done so far (2026-11-26):
- D64 extraction, detokenized listing, disassembly, music map, PRG–D64 diff, PC port review. Tools in `tools/`.
- **Phase 0 harness:** local repo at `mtdrash/`. VICE 3.7.1 (Ubuntu package, which ships without ROMs; ROMs taken from the official SourceForge source tarball), cc65, Xvfb, Emscripten (emsdk via git). `harness/vicemon.py` drives headless `xvic -model vic20ntsc -memory 8k` over the binary monitor; `harness/dump_level1.py` dumps the state at the start of level 1, optionally with an injected RND seed.
- **Cold boot is deterministic:** four boots with different VICE random seeds gave identical mazes, monster positions, RND seed and screen. The boot seed is `80 4F C7 52 58`, the BASIC ROM constant.
- **Phase 4, step 1 done:** `src/core/cbmfloat.c` models the BASIC float routines at byte level, including the rounding byte and the carry passed between routines. `tools/romoracle.py` runs the real ROM routines in py65 as the oracle: 1.12 million random cases across 14 routines, no mismatch. Literal constants come from the ROM's own parser (`tools/gen_literals.py` → `src/core/literals.h`); `.8` parses with rounding byte $80. `src/core/maze.c` (lines 10000–10095, 63000–63040) matches VICE for the cold-boot seed and 224 random seeds.

### Phase 0: Set up and VICE harness (2 days, critical path)
- Create the repo: `docs/`, `orig/` (git-ignored, never published), `tools/`, `src/core/`, `web/`, `tests/`. Move the existing tools in.
- Install VICE 3.x (xvic), cc65 (`da65`), Emscripten and Node. The cloud container now has git access to GitHub (emsdk), apt, SourceForge, PyPI and npm. If the Ubuntu package lacks ROMs or a headless mode, build VICE from the SourceForge tarball (the source includes the ROMs).
- Harness: `xvic -ntsc -memory 8k`, with keys and memory dumps over the binary monitor. Dump at fixed points: screen memory $1000–$11FD, color memory $9400–$95FD, the `Z%` array, `TM`, `PF`, and the RND seed at $8B–$8F.
- Check that two cold boots give identical first mazes.
- Decide C or Rust. Set up CI to build the WASM.

### Phase 1: Annotate the BASIC (1 day)
- Re-tokenize the listing and compare bytes, to check the detokenizer.
- Symbol table for every variable. Mark every `PEEK`, `POKE` and `SYS`.
- `docs/basic-annotated.md`: main-loop flow chart, subroutine list, screen-layout map.

### Phase 2: Machine code and data (0.5 day)
- `docs/ml-annotated.asm`: comment the ~110 instructions (`da65` with an info file for the data ranges).
- `tools/extract_music.py` → `data/music.json`, plus a note on the format.

### Phase 3: Behavioral specification (1 day)
- `docs/spec.md` from 2.2 and 2.3, plus anything Phase 1 finds. Settle open points by experiment in VICE.

### Phase 4: Game core in C (4–5 days)
**Done (2026-11-26).** What was built and how it is verified:

1. `RND` and maze generation (`cbmfloat.c`, `maze.c`): see above.
2. Screen editor (`screen.c`): models the KERNAL's screen output routine by routine (link table, wrap, scroll, colours, quote/insert mode). Fuzzed against the KERNAL in py65: 50,000 random byte sequences, all identical (`make test-screen`).
3. Translation (`game.c`): one `case` per BASIC line, resume points inside lines with delay loops or GOSUBs, an explicit GOSUB stack, `RUN 2` as CLR + restart. No coroutines or Asyncify needed: GET never blocks, so the program is a sequence of steps, each charged in CPU cycles and paid off by `drash_tick()` (60 Hz) before the next one runs. Strings, DATA and DRASH1 come from the user's D64 at build time (`tools/extract_data.py` → `build/gen/drash_data.h`, never committed).
4. Keyboard (`machine.c`): KERNAL key scan with the game's one-key buffer and repeat-all-keys settings. Matches the KERNAL in py65 jiffy for jiffy on 24 hold/release patterns (`make test-keyboard`). Held key: first character at once, first repeat after 19 jiffies, then every 4.
5. Interrupt routine (`machine.c`): music player, countdown and exit-tile colour, reimplemented from the $3EF4 routine. All 8 songs (0–7) give the same sound-register writes jiffy by jiffy as DRASH1's own code in py65, and so do the countdown digits and exit colour over a full 101→0 countdown (`make test-music`).
6. Timing (`timing.h`, generated `timing_table.h`): the original program is profiled on the real ROMs in py65 (`tools/profile_basic.py`, cycle-counted, over a million statement dispatches from bot and random games), and every statement in `game.c` is charged its measured cost (per IF outcome), plus per-character print costs fitted by least squares (about 400 cycles per printable character, 270–320 per cursor move). Interrupt cost measured separately: 400 cycles per jiffy idle, 1,780 with a key held. String garbage collection (about 47,000 cycles, rare) is not modelled yet.
7. Test runners (`tests/run_script.c`, `harness/run_script.py`) dump screen, colour, RND seed, variables, `Z%` and monster positions as JSON; `tools/show_screen.py` prints a dump as text.

Verification against VICE (`make test-vice`):
- **Logic:** the same games played in VICE and in the C core, one scripted key per GET statement, give identical screen RAM, colour RAM, RND seed, variables, maze and monster positions at every checkpoint. Covered: random play with deaths and game-over, and three 1,500-key bot games that play through all 15 levels and win five times between them, so the win sequence is covered too.
- **Timing:** the py65-measured costs made every game a constant 0.25% slower than VICE; after one calibration factor (`T_VICE_SCALE_DIV`), 27–29-minute bot games end within 0.01–0.08% of the original (at most 1.3 s), random play within 0.4%, and intervals between checkpoints within ±0.9% (±2.4% for random play).

Behaviour noted while translating (also for the spec, Phase 3): from level 9 the monster loop skips both moving and saving positions, so monsters stand still and combat only starts when the player walks into one; combat speeds up with the level, because its delay loop is `900-CT*150` iterations (a single one from level 11).

### Phase 5: Web front end

**Done (2026-11-26).** `make web` builds `build/web/drash.html`: one self-contained 98 KB file (core as single-file WASM, front end, synth, character set) that runs from disk or any web server. Personal build: it contains the game data and the VIC-20 character ROM, which are therefore published with it (Section 7.1).

- **Core API** (`src/web/api.c`): reset, options, held key, run n jiffies, and pointers to screen, colour RAM, VIC registers, character set and the batch's sound-register writes (cycle offsets). After a reset the first batch also reports the sound registers, since the loader sets the volume without a write.
- **Pacing:** no Asyncify needed. The page runs as many jiffies as are due against the audio clock (or `performance.now()` without audio), 80 ms ahead; a stall of more than 30 jiffies skips ahead instead of fast-forwarding.
- **Renderer** (`web/main.js`): draws from the VIC registers, not a fixed grid: column and row counts, screen origin (the B-spell shake), border, background, auxiliary colour, inverse mode, multicolour characters (the exit tile), and garbage when the video matrix leaves RAM (the victory flash). NTSC palette from VICE. Pixels are drawn 3x2 for the VIC-20's 1.5:1 pixel shape.
- **Sound** (`web/vic-audio.js`): own implementation of the VIC voices: counters reloaded from `(~reg & 127) << speed`, twisted-ring tone registers, LFSR noise, volume, output filters. Runs as an AudioWorklet (blob URL, then data URL); from `file://` where worklets can't load, the same class runs in a ScriptProcessorNode. Not modelled: the chip's non-linear volume curve.
- **Input:** keyboard (Return/↑ walk, ← → turn, ↓/X turn around, B T S Z X C) and touch-first on-screen controls on touch devices. The core gets the held key and does the KERNAL repeat itself; a press is held at least 60 ms so a quick tap isn't missed between two keyboard scans.
- **UI:** pause (also on tab switch), mute, restart, settings stored in `localStorage`: NTSC/PAL, level time ×1/×2/×3, responsive combat (a key ends the combat delay early), on-screen controls auto/on/off.
- **Checks** (`make test-web`, headless Chromium): the WASM core equals the native core after 900 jiffies; synth pitch within 0.2% of `clock / (16 * reload)` on four voices; the game's music reaches the synth and is audible (a 25-second WAV is saved for listening); level 1 is reached in 14.2 s of real time, as on the VIC-20; keys and on-screen buttons reach the game; phone portrait and landscape fit without scrolling.

- **Debug replays** (Settings → Recorded games): the games used by the VICE tests (random keys, a bot that fights at random, a bot that plays to win) are embedded at build time with a summary from their VICE runs. A replay feeds one recorded key to each GET, holding the countdown as the tests did, with a bar showing GET n/total, level, lives, BASIC line and last key, speeds 1×-8× (muted above 1×), skip to the next level, stop, and take over at the end. `make test-web` replays all eight in the browser and checks that each ends on the same screen, colours, level and lives as the C core's run in the VICE test.
- **Bug found by the replays:** `RUN 2` (game over) copied the whole machine state, about 64 KB with its sound log, onto the stack. Natively that's harmless; in WebAssembly the default stack is 64 KB and the overflow silently overwrote static data. `run2()` now clears around the machine instead of copying it, and the WASM stack is 256 KB.

- **UI themes (Settings → Look):** PETSCII (default: the game's palette, square reverse-video buttons, all text in the VIC-20 ROM font generated at build time by `tools/gen_vicfont.py`, never below 12 px; on touch screens the keys show a big letter with a colour-coded legend), Datasette (tape-deck keys, a tape counter showing the countdown or the replay's GET count), Breadbox (the VIC-20 case and keycaps). `web/themes.css`; `tests/theme_shots.mjs` screenshots each at desktop and phone size and checks it fits.

Not done: an installable PWA (needs a server and a service worker; the single file already works offline).

### Phase 6: Verification (continuous; finish in about 2 days)
See Section 6.

### Phase 7: Packaging (1 day)
- One self-contained page, served locally (`make serve`) or from GitHub Pages: `make publish` copies the build to `site/`, and `.github/workflows/pages.yml` deploys it.
- The repo stays private. `orig/` is git-ignored. The build needs the user's own D64 in `orig/`.
- README: history, credits (Keith Zabalaoui; Kasper Fauerby's 2003 port as prior work), how it was reverse engineered, licensing notes.

## 5. Deliverables

1. `docs/basic-annotated.md`, and the listing with renamed variables (private, under `orig/`).
2. `docs/ml-annotated.asm`, `tools/extract_music.py`, `tools/extract_strings.py`. Generated data goes in `build/` and is never committed.
3. `docs/spec.md`.
4. `src/core/` (C) and `web/`.
5. Test suite and CI that build the WASM and run the tests.
6. A playable personal build (local or offline PWA).

## 6. Verification strategy

- **Oracle:** VICE running the original (NTSC, 8K), driven through the binary monitor.
- **Golden-file tests:** cold-boot RNG state in both builds, the same keys on the same jiffies, then compare screen memory, color memory and `Z%` at checkpoints. Cover at least: title, the first maze for levels 1, 5, 11 and 15, each monster type, a combat win and loss, death, a level exit, a time-out, and the win screen.
- **Maze tests:** run the generator for N levels from known RNG states and compare with VICE's `Z%`, bit for bit.
- **Timing tests:** combat iteration length per monster type and distance, within ±1 jiffy of VICE.
- **Audio:** compare the port's register-write timeline with a VICE trace of $900A–$900E for one full loop of each song. The music player is deterministic, so this should match exactly. Then listen.
- **Manual playthrough:** all 15 levels in both versions side by side.

## 7. Risks and open questions

| Risk | Mitigation |
|---|---|
| Copyright: Sierra's rights are now held by Activision. The music, graphics strings and level logic are all Sierra's. | Originally: personal use only, no public hosting. Changed 2026-12-23: the owner chose to publish the repo and the built page as is, accepting the risk of a takedown request; `orig/` stays git-ignored. To reduce the risk, the extraction step could move into the browser (user supplies their own file), but the C translation of the BASIC is still a derivative work, so permission would still be needed. |
| The PC port is GPLv2. | Decided: reference only. All code is written fresh, so the license stays open. |
| Only one dump of the original exists. | Accept it. The PRG and D64 match byte for byte. Note this in the README. |
| Timing depends on BASIC speed. | Per-line cycle measurements from VICE (3.6). Keep the cost table configurable. |
| Exact RNG replay fails if any float detail differs. | Test `RND` and the maze first (Phase 4, step 1). If BASIC floats turn out to be needed elsewhere, emulate the 5-byte format for those statements too. |
| Toolchain access in the cloud container. | Resolved: git (GitHub), apt, SourceForge, PyPI and npm all work. |

### 7.1 Decisions (2026-11-26)

| Question | Decision |
|---|---|
| Release and data | Personal use only, private repo, no public hosting. **Superseded 2026-12-23:** public repo and GitHub Pages, with the data built in from the owner's own copy in `orig/`. |
| Core language | C11 (labels and `goto` per BASIC line; Emscripten). |
| 2003 PC port | Reference only; no code copied. |
| Mobile input | Touch-first; keyboard always available. |
| Timing and pitch reference | NTSC; PAL as an option. |
| Quality-of-life settings | Responsive combat and longer timer, both off by default. No key remapping, no large-display mode. |

## 8. Rough schedule

About 2 weeks of part-time work. The harness and timing measurements (Phase 0, and step 6 of Phase 4) are the critical path. Phases 1–3 are mostly done.

## 9. Changes from revision 1

- The D64 is a 2002 disk conversion of a cassette release. The packed PRG unpacks to the same bytes. Only one dump exists.
- The PC port is GPLv2 with source, and it differs from the original in combat odds, spawn and teleport ranges, gate color and text. It is a cross-check, not a behavioral reference.
- $3400–$3E10 is 7 songs, not unknown data. There is no custom character set. There are about 110 instructions, not 230. The IRQ also runs the timer (about 200 s per level) and the exit-tile color.
- Lines 2–16 are combat graphics, not title art.
- Monsters move per player action, not once per second. Combat is the real-time part.
- There is no score. Levels 1–14 are random mazes.
- The RNG is unseeded and deterministic from power-on. The plan now copies Commodore's `RND` exactly, instead of seeding from `TI`.
- The tick is 60 Hz on PAL too. PAL/NTSC affects BASIC speed and pitch only.
- Owner decisions recorded (7.1). Toolchain access resolved.
- New: emulating `PRINT`, VIC register effects, the keyboard buffer and repeat model, the blocking-style core with yields, measuring BASIC timing per line, and the noise voice for sound effects (the music uses only the 3 square voices).
