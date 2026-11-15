# headless - deterministic CLI over the pirr core (no rendering)

ROOT ?= ../.. # repo root

BIN = $(ROOT)/headless

-include $(ROOT)/config.mk
include $(ROOT)/Makefile.inc

CFLAGS  += -I$(RLK_DIR) -I$(CORE_DIR)
LDFLAGS += -L$(CORE_DIR) -lpirr-core -L$(RLK_DIR) -lrlk -lm

CFLAGS += $(CFLAGS_SAN) # sanitizers, empty by default (config.mk.example)

all: $(BIN)

$(BIN): main.c $(CORE_LIB)
	$(CC) $(CFLAGS) main.c -o $@ $(LDFLAGS)


lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) main.c

.PHONY: FORCE
FORCE:

$(CORE_LIB): FORCE
	$(MAKE) -C $(CORE_DIR)

clean:
	rm -f $(BIN)

.PHONY: all lint clean
