# pirr - fuzz drivers + tracked oracle reports
#
# Fuzz = oracle gate only: fresh reports are byte-compared against the
# tracked ones (REF=, rc=1 on any diff) and discarded. Record a new oracle
# after an intentional change, then review the git diff before committing:
#   sh fuzz-robustness.sh 1000 > robustness.json
#   sh fuzz-credibility.sh 64   > credibility.json
# then bmake deps (refresh the DEPS stamp in the same commit).

PIRR_ROOT = ${.CURDIR:H}

# OpenBSD malloc(3) hardening for every run under fuzz/ (no-op on glibc)
MALLOC_OPTIONS ?= SCFGJRU

N ?= 1000
M ?= 64

all: fuzz

fuzz: fuzz-robustness fuzz-credibility

fuzz-robustness: $(PIRR_ROOT)/headless
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' REF=robustness.json sh fuzz-robustness.sh $(N) >/dev/null

fuzz-credibility: $(PIRR_ROOT)/headless
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' REF=credibility.json sh fuzz-credibility.sh $(M) >/dev/null

lint:
	shellcheck -s sh *.sh

# headless has no rule here: always delegate to its own make, which
# rebuilds it only when missing or stale (pirr FORCE pattern).
.PHONY: FORCE
FORCE:

$(PIRR_ROOT)/headless: FORCE
	$(MAKE) -C $(PIRR_ROOT)/src/headless

# Nothing is built here: the drivers are scripts, the reports are tracked.
clean:

.PHONY: all fuzz fuzz-robustness fuzz-credibility lint clean
