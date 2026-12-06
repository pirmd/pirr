# pirr - Survival and rebuilding roguelike

-include config.mk
.include "Makefile.inc"

CFLAGS += $(CFLAGS_SAN)

all:
	$(MAKE) -C src/core
	$(MAKE) -C src/replay
	$(MAKE) -C src/cli
	$(MAKE) -C src/app

lint:
	shellcheck -s sh *.sh
	$(MAKE) -C src/core lint
	$(MAKE) -C src/replay lint
	$(MAKE) -C src/cli lint
	$(MAKE) -C src/app lint
	$(MAKE) -C fuzz lint
	$(MAKE) -C test lint

test: all
	$(MAKE) -C test

# Oracle gate. Smoke without the byte-compare: bmake -C fuzz fuzz
# FUZZ_ROB_N=100 FUZZ_CRED_N=16
fuzz: all
	$(MAKE) -C fuzz fuzz

check: lint test fuzz
	$(MAKE) deps

deps:
	RLK_DIR=$(RLK_DIR) PXL_DIR=$(PXL_DIR) sh deps.sh

clean:
	$(MAKE) -C src/core clean
	$(MAKE) -C src/replay clean
	$(MAKE) -C src/cli clean
	$(MAKE) -C src/app clean
	$(MAKE) -C test clean
	$(MAKE) -C fuzz clean

clean-deps:
	$(MAKE) -C $(RLK_DIR) clean
	$(MAKE) -C $(PXL_DIR) clean

.PHONY: all test lint clean clean-deps fuzz check deps
