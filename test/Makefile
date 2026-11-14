# pirr - unit tests + golden replays

TST = test_world test_sim test_metrics

PIRR_DIR=..

-include $(PIRR_DIR)/config.mk
CC     ?= cc
CFLAGS ?= -O0 -g
# Mandatory flags: appended to whatever base came from sys.mk, the
# environment or config.mk -- they can never be lost.
CFLAGS += -std=c99 -Wall -Wextra

include $(PIRR_DIR)/Makefile.inc

CFLAGS  += $(RLK_CFLAGS) $(PIRR_CFLAGS) -I$(PIRR_DIR)/src/core
LDFLAGS += -L$(PIRR_DIR)/src/core -lpirr-core $(RLK_LDLIBS)

GOLDEN != ls golden/*.journal 2>/dev/null

all: $(TST)
	@for t in $(TST); do \
		./$$t >/dev/null || { echo "$$t FAIL"; exit 1; }; \
	done
	@$(MAKE) golden

golden: $(PIRR_DIR)/headless
.if empty(GOLDEN)
	@echo "golden: no replays yet"
.else
	@for j in $(GOLDEN); do \
		base=$${j%.journal}; \
		seed=$$(cat $$base.seed); \
		want=$$(cat $$base.hash); \
		got=$$($(PIRR_DIR)/headless --seed $$seed $$j --hash-only); \
		if [ "$$got" != "$$want" ]; then \
			echo "GOLDEN FAIL $$j: got $$got want $$want"; exit 1; \
		fi; \
	done
	@echo "golden OK"
.endif

.for t in $(TST)
$(t): $(t).c $(PIRR_DIR)/src/core/libpirr-core.a
	$(CC) $(CFLAGS) $(t).c -o $@ $(LDFLAGS)
.endfor

${TST}: $(PIRR_HDR)

.PHONY: FORCE
FORCE:

$(PIRR_DIR)/src/core/libpirr-core.a: FORCE
	$(MAKE) -C $(PIRR_DIR)/src/core

$(PIRR_DIR)/headless: FORCE
	$(MAKE) -C $(PIRR_DIR)/src/headless

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) *.c

clean:
	rm -f $(TST)

.PHONY: all golden lint clean
