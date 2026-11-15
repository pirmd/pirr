# pirr - unit tests + golden replays

ROOT ?= .. # repo root

TST_CORE = test_core_world test_core_sim test_core_metrics
TST_APP  = test_app_tiles test_app_render

-include $(ROOT)/config.mk
include $(ROOT)/Makefile.inc

CFLAGS  += -I$(RLK_DIR) -I$(PXL_DIR) -I$(CORE_DIR) -I$(ROOT)/src/app
LDFLAGS += -L$(CORE_DIR) -lpirr-core -L$(RLK_DIR) -lrlk -lm

CFLAGS += $(CFLAGS_SAN) # sanitizers, empty by default (config.mk.example)

# OpenBSD malloc(3) hardening for every run under test/ (no-op on glibc).
MALLOC_OPTIONS ?= SCFGJRU
.export MALLOC_OPTIONS

TST = $(TST_CORE) $(TST_APP)

all: test golden

test: $(TST)
	@for t in $(TST); do \
		./$${t} >/dev/null || { echo "$${t} FAIL"; exit 1; }; \
		done

.for t in $(TST_CORE)
$(t): $(t).c $(CORE_LIB)
	$(CC) $(CFLAGS) $(t).c -o $@ $(LDFLAGS)
.endfor

# App tests: one rule for both, link everything (`all` builds the libs
# anyway; static archives only pull referenced members).
.for t in $(TST_APP)
$(t): $(t).c $(ROOT)/src/app/tiles.c $(ROOT)/src/app/render.c \
	$(ROOT)/src/app/tiles.h $(ROOT)/src/app/render.h $(ROOT)/src/app/palette.h \
	$(ROOT)/src/app/sprite.h $(CORE_LIB) $(PXL_DIR)/libpxl.a
	$(CC) $(CFLAGS) $(t).c $(ROOT)/src/app/tiles.c $(ROOT)/src/app/render.c -o $@ \
		$(LDFLAGS) -L$(PXL_DIR) -lpxl
.endfor


GOLDEN != ls golden/*.journal 2>/dev/null

golden: $(ROOT)/headless
	@for j in $(GOLDEN); do \
		base=$${j%.journal}; \
		seed=$$(cat $$base.seed); \
		got=$$($(ROOT)/headless --seed $$seed $$j --hash-only); \
		want=$$(cat $$base.hash); \
		if [ "$$got" != "$$want" ]; then \
			echo "GOLDEN FAIL $$j: got $$got want $$want"; exit 1; \
		fi; \
	done


# Fuzz = oracle gate only: fresh reports are byte-compared against the
# tracked ones (REF=, rc=1 on any diff) and discarded. Record a new oracle
# after an intentional change, then review the git diff before committing:
#   sh test/fuzz-robustness.sh 1000 > test/fuzz/robustness.json
#   sh test/fuzz-credibility.sh 64   > test/fuzz/credibility.json
# then bmake deps (refresh the DEPS stamp in the same commit), review git diff
fuzz: fuzz-robustness fuzz-credibility

N ?= 1000
fuzz-robustness: $(ROOT)/headless
	REF=fuzz/robustness.json sh fuzz-robustness.sh $(N) >/dev/null

M ?= 64
fuzz-credibility: $(ROOT)/headless
	REF=fuzz/credibility.json sh fuzz-credibility.sh $(M) >/dev/null

lint:
	shellcheck -s sh *.sh
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) *.c

# The lib has no rule here: always delegate to the parent make, which
# rebuilds it only when missing or stale (pirr FORCE pattern).
.PHONY: FORCE
FORCE:
.PHONY: FORCE

$(CORE_LIB): FORCE
	$(MAKE) -C $(CORE_DIR)

$(ROOT)/headless: FORCE
	$(MAKE) -C $(ROOT)/src/headless

$(PXL_DIR)/libpxl.a: FORCE
	$(MAKE) -C $(PXL_DIR)

clean:
	rm -f $(TST)

.PHONY: all golden lint clean fuzz fuzz-robustness fuzz-credibility
