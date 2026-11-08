# pirr - game binary: pxl window + input + rendering over the core

BIN = $(PIRR_DIR)/pirr

SRC = main.c render.c tiles.c
HDR = render.h tiles.h palette.h sprite.h

PIRR_DIR=../..

-include $(PIRR_DIR)/config.mk
CC     ?= cc
CFLAGS ?= -O0 -g
# Mandatory flags: appended to whatever base came from sys.mk, the
# environment or config.mk -- they can never be lost.
CFLAGS += -std=c99 -Wall -Wextra

include $(PIRR_DIR)/Makefile.inc
.include "$(PXL_DIR)/Makefile.inc"

CFLAGS  += $(RLK_CFLAGS) $(PIRR_CFLAGS) $(PXL_CFLAGS) -I$(PIRR_DIR)/src/core
LDFLAGS += -L$(PIRR_DIR)/src/core -lpirr-core $(RLK_LDLIBS) $(PXL_LDLIBS)

all: $(BIN)

$(BIN): $(SRC) $(HDR) $(PIRR_DIR)/src/core/libpirr-core.a $(PXL_DIR)/libpxl.a
	$(CC) $(CFLAGS) $(SRC) -o $@ $(LDFLAGS)

# Libs are re-evaluated by their own sub-make on every run: a rule gated on
# the archive's existence alone would keep a stale backend after a
# PXL_BACKEND switch. The sub-make no-ops when its objects are current.
.PHONY: FORCE
FORCE:

$(PIRR_DIR)/src/core/libpirr-core.a: FORCE
	$(MAKE) -C $(PIRR_DIR)/src/core

$(PXL_DIR)/libpxl.a: FORCE
	$(MAKE) -C $(PXL_DIR) PXL_BACKEND=$(PXL_BACKEND)

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) $(SRC) $(HDR)

clean:
	rm -f $(BIN)

.PHONY: all lint clean
