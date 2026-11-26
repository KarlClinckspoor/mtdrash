# Escape from Mt. Drash port. Private, personal build: needs orig/ (see README).
CC      ?= cc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra
PY      ?= .venv/bin/python
CORE    := src/core/cbmfloat.c src/core/maze.c

.PHONY: all test test-vice test-float test-screen test-maze test-logic test-timing test-music test-keyboard bot-games timing literals venv clean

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

venv:
	python3 -m venv .venv && .venv/bin/pip install -q py65 numpy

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
