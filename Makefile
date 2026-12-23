# Escape from Mt. Drash port. Building needs orig/ (see README).
CC      ?= cc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra
PY      ?= .venv/bin/python
CORE    := src/core/cbmfloat.c src/core/maze.c

.PHONY: all test test-vice test-float test-screen test-maze test-logic test-timing test-music test-keyboard bot-games timing web publish serve test-web literals venv music clean

all: build/maze_check build/run_script

build/maze_check: tests/maze_check.c $(CORE) src/core/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DDRASH_NO_MACHINE -o $@ tests/maze_check.c src/core/cbmfloat.c src/core/maze.c

GEN     := build/gen/drash_data.h
GAME    := src/core/cbmfloat.c src/core/maze.c src/core/screen.c src/core/machine.c src/core/game.c

$(GEN): tools/extract_data.py orig/Escape_from_Mount_Drash.d64
	python3 -I tools/extract_data.py orig/Escape_from_Mount_Drash.d64 $@

build/run_script: tests/run_script.c $(GAME) src/core/*.h $(GEN)
	$(CC) $(CFLAGS) -Ibuild/gen -o $@ tests/run_script.c $(GAME)

build/music_check: tests/music_check.c src/core/machine.c src/core/screen.c src/core/*.h $(GEN)
	$(CC) $(CFLAGS) -Ibuild/gen -o $@ tests/music_check.c src/core/machine.c src/core/screen.c

build/key_check: tests/key_check.c src/core/machine.c src/core/screen.c src/core/*.h $(GEN)
	$(CC) $(CFLAGS) -Ibuild/gen -o $@ tests/key_check.c src/core/machine.c src/core/screen.c

# keyboard scan and repeat vs the KERNAL in py65
test-keyboard: build/key_check
	$(PY) tests/test_keyboard.py

# music player vs DRASH1's routine in py65
test-music: build/music_check
	$(PY) tests/test_music.py

# whole game vs the original in VICE, one scripted key per GET
test-logic: build/run_script
	$(PY) tests/test_logic_vs_vice.py 4 300 1

# timing of the timed C core vs VICE (uses the dumps from test-logic)
test-timing: build/run_script
	$(PY) tests/test_timing_vs_vice.py

# record bot games (keys per GET) on the original in py65, for tests and profiling
bot-games:
	$(PY) tools/make_bot_games.py 3 1500 200

# regenerate src/core/timing_table.h by profiling the original (slow: ~20 min)
timing:
	$(PY) tools/make_timing.py

# ---- web front end (the build contains the game data) ----
EMCC    ?= emcc
NODE    ?= $(shell command -v node)
WEBSRC  := src/web/api.c $(GAME)

build/gen/chargen.h: tools/gen_chargen.py orig/rom/chargen-901460-03.bin
	python3 -I tools/gen_chargen.py orig/rom/chargen-901460-03.bin $@

build/web/drash_core.js: $(WEBSRC) src/core/*.h $(GEN) build/gen/chargen.h
	@mkdir -p build/web
	$(EMCC) -std=c11 -O2 -Wall -Wextra -Ibuild/gen $(WEBSRC) -o $@ \
	  -sMODULARIZE=1 -sEXPORT_NAME=DrashCore -sENVIRONMENT=web -sSINGLE_FILE=1 \
	  -sINITIAL_MEMORY=4194304 -sSTACK_SIZE=262144 -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPU32,HEAP32

build/gen/vicfont.woff: tools/gen_vicfont.py orig/rom/chargen-901460-03.bin
	$(PY) tools/gen_vicfont.py orig/rom/chargen-901460-03.bin $@

build/web/drash.html: build/web/drash_core.js web/index.html web/main.js web/vic-audio.js web/themes.css build/gen/vicfont.woff tools/build_web.py
	python3 -I tools/build_web.py build/web/drash_core.js $@

web: build/web/drash.html

# copy the build to site/, which GitHub Pages serves (commit it to deploy)
publish: web
	@mkdir -p site
	cp build/web/drash.html site/index.html

build/tick_dump: tests/tick_dump.c $(GAME) src/core/*.h $(GEN)
	$(CC) $(CFLAGS) -Ibuild/gen -o $@ tests/tick_dump.c $(GAME)

# the web build in headless Chromium: WASM = native core, synth pitch, music,
# keys and touch buttons, phone layouts (screenshots in build/shots)
test-web: web build/tick_dump
	@mkdir -p build/shots
	build/tick_dump 900 > build/tick900.txt
	$(NODE) tests/web_check.mjs build/web/drash.html build/tick900.txt build/shots

# serve the build locally: http://localhost:8020/drash.html
serve: web
	cd build/web && python3 -m http.server 8020

# the seven songs as MIDI, WAV and note lists in play/music (personal: game data)
music:
	python3 -I tools/extract_music.py orig/Escape_from_Mount_Drash.d64 play/music
	$(NODE) tools/render_music.mjs play/music

venv:
	python3 -m venv .venv && .venv/bin/pip install -q py65 numpy fonttools

literals:
	$(PY) tools/gen_literals.py src/core/literals.h

# fast tests: models against the ROMs in py65 (no emulator needed)
test: test-float test-screen test-music test-keyboard

# tests against the original running in VICE
test-vice: test-maze test-logic test-timing

# C float model vs the BASIC ROM in py65 (no emulator needed)
test-float:
	$(PY) tests/test_cbmfloat.py 3000 1

# C screen editor model vs the KERNAL ROM in py65 (no emulator needed)
test-screen:
	$(PY) tests/test_screen.py 20000 1

# C level generator vs the original game in VICE
test-maze: build/maze_check
	$(PY) tests/test_maze_vs_vice.py 24 7 6

clean:
	rm -rf build
