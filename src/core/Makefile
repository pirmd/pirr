# pirr core - headless deterministic simulation (depends on rlk only)

PIRR_ROOT = ${.CURDIR:H:H}

LIB = libpirr-core.a

SRC = action.c action_log.c world.c metrics.c sim.c entity.c
HDR = pirr.h action.h action_log.h world.h metrics.h sim.h entity.h
IHDR = io_util.h

-include $(PIRR_ROOT)/config.mk
.include "$(PIRR_ROOT)/Makefile.inc"

CFLAGS += -ffp-contract=off
CFLAGS += -I$(RLK_DIR)

CFLAGS += $(CFLAGS_SAN)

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
