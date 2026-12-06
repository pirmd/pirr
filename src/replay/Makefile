# pirr replay - replay engine over an action log (depends on core + rlk)

PIRR_ROOT = ${.CURDIR:H:H}

LIB = libpirr-replay.a

SRC = replay.c inspect.c cond.c shot.c report.c
HDR = replay.h

-include $(PIRR_ROOT)/config.mk
.include "$(PIRR_ROOT)/Makefile.inc"

CFLAGS += -I$(RLK_DIR) -I$(CORE_DIR)

CFLAGS += $(CFLAGS_SAN)

all: $(LIB)

OBJ = ${SRC:.c=.o}

$(OBJ): $(HDR) $(CORE_LIB) $(RLK_DIR)/librlk.a

$(LIB): $(OBJ)
	rm -f $@
	ar rcs $@ $(OBJ)

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) $(SRC) $(HDR)

.PHONY: FORCE
FORCE:

$(CORE_LIB): FORCE
	$(MAKE) -C $(CORE_DIR)

$(RLK_DIR)/librlk.a: FORCE
	$(MAKE) -C $(RLK_DIR)

clean:
	rm -f *.o $(LIB)

.PHONY: all lint clean
