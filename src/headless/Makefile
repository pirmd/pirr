# headless - deterministic CLI over the pirr core (no rendering)

BIN = $(PIRR_DIR)/headless

PIRR_DIR=../..

-include $(PIRR_DIR)/config.mk
CC     ?= cc
CFLAGS ?= -O0 -g
# Mandatory flags: appended to whatever base came from sys.mk, the
# environment or config.mk -- they can never be lost.
CFLAGS += -std=c99 -Wall -Wextra

include $(PIRR_DIR)/Makefile.inc

CFLAGS  += $(RLK_CFLAGS) $(PIRR_CFLAGS) -I$(PIRR_DIR)/src/core
LDFLAGS += -L$(PIRR_DIR)/src/core -lpirr-core $(RLK_LDLIBS)

all: $(BIN)

$(BIN): main.c $(PIRR_DIR)/src/core/libpirr-core.a
	$(CC) $(CFLAGS) main.c -o $@ $(LDFLAGS)

.PHONY: FORCE
FORCE:

$(PIRR_DIR)/src/core/libpirr-core.a: FORCE
	$(MAKE) -C $(PIRR_DIR)/src/core

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) main.c

clean:
	rm -f $(BIN)

.PHONY: all lint clean
