# pirr-cli - deterministic CLI over the pirr core (no rendering)

PIRR_ROOT = ${.CURDIR:H:H}

BIN = $(PIRR_ROOT)/pirr-cli

-include $(PIRR_ROOT)/config.mk
.include "$(PIRR_ROOT)/Makefile.inc"

CFLAGS  += -I$(RLK_DIR) -I$(CORE_DIR) -I$(REPLAY_DIR)
LDFLAGS += -L$(REPLAY_DIR) -lpirr-replay -L$(CORE_DIR) -lpirr-core \
	-L$(RLK_DIR) -lrlk -lm

CFLAGS += $(CFLAGS_SAN)

all: $(BIN)

$(BIN): main.c $(CORE_LIB) $(REPLAY_LIB)
	$(CC) $(CFLAGS) main.c -o $@ $(LDFLAGS)

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) main.c

.PHONY: FORCE
FORCE:

$(CORE_LIB): FORCE
	$(MAKE) -C $(CORE_DIR)

$(REPLAY_LIB): FORCE
	$(MAKE) -C $(REPLAY_DIR)

clean:
	rm -f $(BIN)

.PHONY: all lint clean
