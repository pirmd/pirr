# fuzz_* harnesses + oracle gate

PIRR_ROOT = ${.CURDIR:H}

BINS = fuzz_log fuzz_raw fuzz_save fuzz_robustness fuzz_credibility
TST = test_fuzz

ENG = fuzz.c
HDR = fuzz.h
SRC = $(BINS:=.c) test_fuzz.c

-include $(PIRR_ROOT)/config.mk
.include "$(PIRR_ROOT)/Makefile.inc"

CFLAGS  += -I$(RLK_DIR) -I$(CORE_DIR) -I$(REPLAY_DIR)
CFLAGS  += -I.

LDFLAGS += -L$(REPLAY_DIR) -lpirr-replay -L$(CORE_DIR) -lpirr-core
LDFLAGS += -L$(RLK_DIR) -lrlk -lm

CFLAGS += $(CFLAGS_SAN)

# OpenBSD malloc(3) hardening for every run under fuzz/ (no-op on glibc)
MALLOC_OPTIONS ?= SCFGJRU

FUZZ_ROB_N ?= 1000
FUZZ_CRED_N ?= 64

all: fuzz

# fuzz/ owns the fuzz engine and its tests (fuzz.h contract); the root
# gate reaches them through here, test/ knows nothing about fuzz/.
test: $(TST)
	@for t in $(TST); do \
		MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./$$t >/dev/null \
			|| { echo "$$t FAIL"; exit 1; }; \
	done

fuzz: $(BINS) test
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./fuzz_robustness $(FUZZ_ROB_N) \
		--ref golden/robustness.json >/dev/null
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./fuzz_credibility $(FUZZ_CRED_N) \
		--ref golden/credibility.json >/dev/null
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./fuzz_credibility 4 --runs >/dev/null

# Re-record the tracked oracles in golden/.
record: fuzz_robustness fuzz_credibility
	./fuzz_robustness $(FUZZ_ROB_N) > golden/robustness.json
	./fuzz_credibility $(FUZZ_CRED_N) > golden/credibility.json

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) $(ENG) $(SRC) $(HDR)

.for b in $(BINS) $(TST)
$(b): $(b).c $(ENG) $(HDR) $(CORE_LIB) $(REPLAY_LIB)
	$(CC) $(CFLAGS) $(b).c $(ENG) -o $@ $(LDFLAGS)
.endfor

clean:
	rm -f $(BINS) $(TST)

# The libs have no local rule: delegate to their own make (rebuilds only
# when missing or stale).
.PHONY: FORCE
FORCE:

$(CORE_LIB): FORCE
	$(MAKE) -C $(CORE_DIR)

$(REPLAY_LIB): FORCE
	$(MAKE) -C $(REPLAY_DIR)

.PHONY: all fuzz test record lint clean
