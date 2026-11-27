# pirr - unit tests + golden replays

PIRR_ROOT = ${.CURDIR:H}

TST_CORE = test_core_world test_core_sim test_core_entity test_core_items test_core_metrics
TST_APP  = test_app_tiles test_app_render

-include $(PIRR_ROOT)/config.mk
.include "$(PIRR_ROOT)/Makefile.inc"

CFLAGS  += -I$(RLK_DIR) -I$(PXL_DIR) -I$(CORE_DIR) -I$(PIRR_ROOT)/src/app
LDFLAGS += -L$(CORE_DIR) -lpirr-core -L$(RLK_DIR) -lrlk -lm

CFLAGS += $(CFLAGS_SAN)

# OpenBSD malloc(3) hardening for every run under test/ (no-op on glibc)
MALLOC_OPTIONS ?= SCFGJRU

TST = $(TST_CORE) $(TST_APP)

all: test golden

test: $(TST)
	@for t in $(TST); do \
		MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./$${t} >/dev/null || { echo "$${t} FAIL"; exit 1; }; \
		done

.for t in $(TST_CORE)
$(t): $(t).c $(CORE_LIB)
	$(CC) $(CFLAGS) $(t).c -o $@ $(LDFLAGS)
.endfor

.for t in $(TST_APP)
$(t): $(t).c $(PIRR_ROOT)/src/app/tiles.c $(PIRR_ROOT)/src/app/render.c \
	$(PIRR_ROOT)/src/app/tiles.h $(PIRR_ROOT)/src/app/render.h $(PIRR_ROOT)/src/app/palette.h \
	$(PIRR_ROOT)/src/app/sprite.h $(CORE_LIB) $(PXL_DIR)/libpxl.a
	$(CC) $(CFLAGS) $(t).c $(PIRR_ROOT)/src/app/tiles.c $(PIRR_ROOT)/src/app/render.c -o $@ \
		$(LDFLAGS) -L$(PXL_DIR) -lpxl
.endfor


GOLDEN != ls golden/*.journal 2>/dev/null

golden: $(PIRR_ROOT)/headless
	@for j in $(GOLDEN); do \
		got=$$(MALLOC_OPTIONS='$(MALLOC_OPTIONS)' $(PIRR_ROOT)/headless --hash-only $$j); \
		want=$$(sed -n 's/^# hash //p' $$j); \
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
fuzz-robustness: $(PIRR_ROOT)/headless
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' REF=fuzz/robustness.json sh fuzz-robustness.sh $(N) >/dev/null

M ?= 64
fuzz-credibility: $(PIRR_ROOT)/headless
	MALLOC_OPTIONS='$(MALLOC_OPTIONS)' REF=fuzz/credibility.json sh fuzz-credibility.sh $(M) >/dev/null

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

$(PIRR_ROOT)/headless: FORCE
	$(MAKE) -C $(PIRR_ROOT)/src/headless

$(PXL_DIR)/libpxl.a: FORCE
	$(MAKE) -C $(PXL_DIR)

clean:
	rm -f $(TST)

.PHONY: all golden lint clean fuzz fuzz-robustness fuzz-credibility
