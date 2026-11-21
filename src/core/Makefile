# pirr core - headless deterministic simulation (depends on rlk only)

ROOT ?= ../.. # repo root

LIB = libpirr-core.a

SRC = action.c world.c sim.c
HDR = pirr.h action.h world.h sim.h
IHDR = io_util.h # internal header, not public API (not included by pirr.h)

-include $(ROOT)/config.mk
include $(ROOT)/Makefile.inc

CFLAGS += -ffp-contract=off      # Determinism contract
CFLAGS += -I$(RLK_DIR)

CFLAGS += $(CFLAGS_SAN) # sanitizers, empty by default (config.mk.example)

all: $(LIB)

OBJ = ${SRC:.c=.o}

$(OBJ): $(HDR) $(IHDR) $(RLK_DIR)/librlk.a

$(LIB): $(OBJ)
	rm -f $@
	ar rcs $@ $(OBJ)

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) $(SRC) $(HDR) $(IHDR)

.PHONY: FORCE
FORCE:

$(RLK_DIR)/librlk.a: FORCE
	$(MAKE) -C $(RLK_DIR)

clean:
	rm -f *.o $(LIB)

.PHONY: all lint clean
