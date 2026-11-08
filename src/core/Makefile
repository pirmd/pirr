# pirr core - headless deterministic simulation (depends on rlk only)

LIB = libpirr-core.a

SRC = action.c world.c sim.c
HDR = pirr.h action.h world.h sim.h

PIRR_DIR=../..

-include $(PIRR_DIR)/config.mk
CC     ?= cc
CFLAGS ?= -O0 -g
# Mandatory flags: appended to whatever base came from sys.mk, the
# environment or config.mk -- they can never be lost.
CFLAGS += -std=c99 -Wall -Wextra

include $(PIRR_DIR)/Makefile.inc

CFLAGS += $(RLK_CFLAGS) $(PIRR_CFLAGS)

all: $(LIB)

OBJ = ${SRC:.c=.o}

$(OBJ): $(HDR) $(RLK_DIR)/librlk.a

$(LIB): $(OBJ)
	rm -f $@
	ar rcs $@ $(OBJ)

.PHONY: FORCE
FORCE:

$(RLK_DIR)/librlk.a: FORCE
	$(MAKE) -C $(RLK_DIR)

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) $(SRC) $(HDR)

clean:
	rm -f *.o $(LIB)

.PHONY: all lint clean
