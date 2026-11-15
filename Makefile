# pirr - Survival and rebuilding roguelike
#
# Binaries: ./pirr (game, pxl) and ./headless (CLI over the core).

-include config.mk
CC     ?= cc
CFLAGS ?= -O0 -g
# Mandatory flags: appended to whatever base came from sys.mk, the
# environment or config.mk -- they can never be lost.
CFLAGS += -std=c99 -Wall -Wextra

include Makefile.inc

all:
	$(MAKE) -C src/core
	$(MAKE) -C src/headless
	$(MAKE) -C src/app

test: all
	$(MAKE) -C test

lint:
	shellcheck -s sh check.sh deps.sh test/fuzz.sh test/worldcheck.sh
	$(MAKE) -C src/core lint
	$(MAKE) -C src/headless lint
	$(MAKE) -C src/app lint
	$(MAKE) -C test lint

clean:
	$(MAKE) -C src/core clean
	$(MAKE) -C src/headless clean
	$(MAKE) -C src/app clean
	$(MAKE) -C test clean
	rm -f pirr headless
# Also reset the dep libs: a backend switch (PXL_BACKEND) or a changed
# source list must not keep stale archive members in libpxl.a/librlk.a.
	$(MAKE) -C $(RLK_DIR) clean
	$(MAKE) -C $(PXL_DIR) clean PXL_BACKEND=$(PXL_BACKEND)

replay: all
.if empty(SEED) || empty(JOURNAL)
	@echo "usage: make replay SEED=<n> JOURNAL=<file>"
	@exit 1
.else
	./headless --seed $(SEED) $(JOURNAL)
.endif

# shots: offscreen deterministic captures of a replay as P6 PPM frames in
# SHOTS_DIR (no display needed). For devlog images, convert a frame:
#   convert shots/shot-0001.ppm devlog/img/x.png
# usage: make shots SEED=<n> JOURNAL=<file> [FRAMES=8] [SHOTS_DIR=shots]
SHOTS_DIR ?= shots
FRAMES ?= 8

shots: all
.if empty(SEED) || empty(JOURNAL)
	@echo "usage: make shots SEED=<n> JOURNAL=<file> [FRAMES=<n>] [SHOTS_DIR=<dir>]"
	@exit 1
.else
	./pirr --seed $(SEED) --journal $(JOURNAL) --frames $(FRAMES) --shots-dir $(SHOTS_DIR)
.endif

# fuzz: N seeds (default 1000) x deterministic walk -> JSON report on stdout,
# redirected here to test/fuzz/report.json (tracked; its git diff is the
# non-regression oracle on worldgen changes, reviewed at commit time).
# Only headless is built, not the pxl app.
N ?= 1000

fuzz:
	$(MAKE) -C src/headless
	@mkdir -p test/fuzz
	@sh test/fuzz.sh $(N) > test/fuzz/report.json

# worldcheck: credibility check of generated worlds, seeds 1..M (default
# 64) at init state -> JSON on stdout, redirected here to
# test/worldcheck/report.json (tracked; its git diff is the non-regression
# oracle on worldgen changes, like fuzz). Only headless is built, not the
# pxl app.
M ?= 64

worldcheck:
	$(MAKE) -C src/headless
	@mkdir -p test/worldcheck
	@sh test/worldcheck.sh $(M) > test/worldcheck/report.json

# check: full gate (check.sh): lint + tests + goldens on both pxl
# backends, then make fuzz. Slow (~5 min, fuzz dominates); quick gate: test.
check:
	@sh ./check.sh

.PHONY: all test lint clean replay shots fuzz worldcheck check
