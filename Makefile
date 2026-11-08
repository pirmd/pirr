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
	./headless --seed $(SEED) --journal $(JOURNAL)
.endif

.PHONY: all test lint clean replay
