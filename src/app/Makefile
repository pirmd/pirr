# pirr - game binary: pxl window + input + rendering over the core

ROOT ?= ../.. # repo root

BIN = $(ROOT)/pirr

SRC = main.c render.c tiles.c
HDR = render.h tiles.h palette.h sprite.h

-include $(ROOT)/config.mk
include $(ROOT)/Makefile.inc
.include "$(PXL_DIR)/pxl.mk" # pxl's exported contract (PXL_* vars)

CFLAGS  += -I$(RLK_DIR) $(PXL_CFLAGS) -I$(CORE_DIR)
LDFLAGS += -L$(CORE_DIR) -lpirr-core -L$(RLK_DIR) -lrlk -lm $(PXL_LDLIBS)

CFLAGS += $(CFLAGS_SAN) # sanitizers, empty by default (config.mk.example)

all: $(BIN)

$(BIN): $(SRC) $(HDR) $(CORE_LIB) $(PXL_DIR)/libpxl.a
	$(CC) $(CFLAGS) $(SRC) -o $@ $(LDFLAGS)

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) $(SRC) $(HDR)

.PHONY: FORCE
FORCE:

$(CORE_LIB): FORCE
	$(MAKE) -C $(CORE_DIR)

$(PXL_DIR)/libpxl.a: FORCE
	$(MAKE) -C $(PXL_DIR)

clean:
	rm -f $(BIN)

.PHONY: all lint clean
