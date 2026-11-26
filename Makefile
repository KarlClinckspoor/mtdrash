# Escape from Mt. Drash port. Private, personal build: needs orig/ (see README).
CC      ?= cc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra
PY      ?= .venv/bin/python
CORE    := src/core/cbmfloat.c src/core/maze.c

.PHONY: all test test-float test-maze literals venv clean

all: build/maze_check

build/maze_check: tests/maze_check.c $(CORE) src/core/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ tests/maze_check.c $(CORE)

venv:
	python3 -m venv .venv && .venv/bin/pip install -q py65

literals:
	$(PY) tools/gen_literals.py src/core/literals.h

test: test-float test-maze

# C float model vs the BASIC ROM in py65 (no emulator needed)
test-float:
	$(PY) tests/test_cbmfloat.py 3000 1

# C level generator vs the original game in VICE
test-maze: build/maze_check
	$(PY) tests/test_maze_vs_vice.py 24 7 6

clean:
	rm -rf build
