# fuzz_* harnesses + oracle gate

PIRR_ROOT = ${.CURDIR:H}

# Two harness families on the fuzz engine :
#   AFL_BINS    crash-hunting stdin targets for afl-fuzz/zzuf -- no gate
#               runs the campaign, `test` smoke-runs each once
#   ORACLE_BINS deterministic seeded campaigns -- the `fuzz` target
#               byte-compares their reports against golden/
AFL_BINS = fuzz_log fuzz_raw fuzz_save
ORACLE_BINS = fuzz_robustness fuzz_credibility
BINS = $(AFL_BINS) $(ORACLE_BINS)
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

# Smoke of the crash targets: valid input -> rc 0, near-miss -> rc 3.
test: $(AFL_BINS) $(TST)
	@for t in $(TST); do \
		MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./$$t >/dev/null \
			|| { echo "$$t FAIL"; exit 1; }; \
	done
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./fuzz_log < in/golden-survive-42.txt >/dev/null \
		|| { echo "fuzz_log smoke FAIL"; exit 1; }
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./fuzz_log < in/nm-empty.txt >/dev/null; \
		rc=$$?; [ $$rc -eq 3 ] || { echo "fuzz_log nm smoke FAIL (rc=$$rc)"; exit 1; }
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./fuzz_raw < in/policy-1.txt >/dev/null \
		|| { echo "fuzz_raw smoke FAIL"; exit 1; }
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./fuzz_save < /dev/null >/dev/null; \
		rc=$$?; [ $$rc -eq 3 ] || { echo "fuzz_save smoke FAIL (rc=$$rc)"; exit 1; }

# Oracle gate: deterministic seeded campaigns, fresh report byte-compared
# against the tracked one (rc 1 on any drift).
fuzz: $(ORACLE_BINS) test
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./fuzz_robustness $(FUZZ_ROB_N) \
		--ref golden/robustness.json >/dev/null
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./fuzz_credibility $(FUZZ_CRED_N) \
		--ref golden/credibility.json >/dev/null
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./fuzz_credibility 4 --runs >/dev/null

# Re-record the tracked oracles in golden/.
record: $(ORACLE_BINS)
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
