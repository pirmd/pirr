# pirr - Survival and rebuilding roguelike

-include config.mk
include Makefile.inc

CFLAGS += $(CFLAGS_SAN) # sanitizers, empty by default

all:
	$(MAKE) -C src/core
	$(MAKE) -C src/headless
	$(MAKE) -C src/app

lint:
	shellcheck -s sh *.sh
	@! grep -rnE 'assert\(.*[a-z_][A-Za-z0-9_]*\(' src/ \
	  || { echo 'lint: call inside assert (vanishes under -DNDEBUG)'; exit 1; }
	$(MAKE) -C src/core lint
	$(MAKE) -C src/headless lint
	$(MAKE) -C src/app lint
	$(MAKE) -C test lint

test: all
	$(MAKE) -C test

fuzz: all
	$(MAKE) -C test fuzz

check: lint test fuzz
	$(MAKE) deps

deps:
	RLK_DIR=$(RLK_DIR) PXL_DIR=$(PXL_DIR) sh deps.sh

clean:
	$(MAKE) -C src/core clean
	$(MAKE) -C src/headless clean
	$(MAKE) -C src/app clean
	$(MAKE) -C test clean

clean-deps:
	$(MAKE) -C $(RLK_DIR) clean
	$(MAKE) -C $(PXL_DIR) clean

.PHONY: all test lint clean clean-deps fuzz check deps
