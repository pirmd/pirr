# pirr - game binary: pxl window + input + rendering over the core

PIRR_ROOT = ${.CURDIR:H:H}

BIN = $(PIRR_ROOT)/pirr

SRC = main.c render.c tiles.c
HDR = render.h tiles.h palette.h sprite.h

-include $(PIRR_ROOT)/config.mk
.include "$(PIRR_ROOT)/Makefile.inc"
# pxl's exported contract (PXL_* vars)
.include "$(PXL_DIR)/pxl.mk"

CFLAGS  += -I$(RLK_DIR) $(PXL_CFLAGS) -I$(CORE_DIR) -I$(REPLAY_DIR)
LDFLAGS += -L$(REPLAY_DIR) -lpirr-replay -L$(CORE_DIR) -lpirr-core \
	-L$(RLK_DIR) -lrlk -lm $(PXL_LDLIBS)

CFLAGS += $(CFLAGS_SAN)

all: $(BIN)

$(BIN): $(SRC) $(HDR) $(CORE_LIB) $(REPLAY_LIB) $(PXL_DIR)/libpxl.a
	$(CC) $(CFLAGS) $(SRC) -o $@ $(LDFLAGS)

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) $(SRC) $(HDR)

.PHONY: FORCE
FORCE:

$(CORE_LIB): FORCE
	$(MAKE) -C $(CORE_DIR)

$(REPLAY_LIB): FORCE
	$(MAKE) -C $(REPLAY_DIR)

$(PXL_DIR)/libpxl.a: FORCE
	$(MAKE) -C $(PXL_DIR)

clean:
	rm -f $(BIN)

.PHONY: all lint clean
