# pirr - unit tests + golden replays

PIRR_ROOT = ${.CURDIR:H}

TST_CORE = test_core_world test_core_sim test_core_entity test_core_items test_core_metrics
TST_REPLAY = test_replay
TST_APP  = test_app_tiles test_app_render
TST_FUZZ = test_fuzz

-include $(PIRR_ROOT)/config.mk
.include "$(PIRR_ROOT)/Makefile.inc"

CFLAGS  += -I$(RLK_DIR) -I$(PXL_DIR) -I$(CORE_DIR) -I$(REPLAY_DIR) -I$(PIRR_ROOT)/src/app -I$(PIRR_ROOT)/fuzz
LDFLAGS += -L$(REPLAY_DIR) -lpirr-replay -L$(CORE_DIR) -lpirr-core -L$(RLK_DIR) -lrlk -lm

CFLAGS += $(CFLAGS_SAN)

# OpenBSD malloc(3) hardening for every run under test/ (no-op on glibc)
MALLOC_OPTIONS ?= SCFGJRU

TST = $(TST_CORE) $(TST_REPLAY) $(TST_APP) $(TST_FUZZ)

all: test golden

test: $(TST)
	@for t in $(TST); do \
		MALLOC_OPTIONS='$(MALLOC_OPTIONS)' ./$${t} >/dev/null || { echo "$${t} FAIL"; exit 1; }; \
		done

.for t in $(TST_CORE)
$(t): $(t).c $(CORE_LIB)
	$(CC) $(CFLAGS) $(t).c -o $@ $(LDFLAGS)
.endfor

test_replay: test_replay.c shot.c shot.h $(REPLAY_LIB) $(CORE_LIB)
	$(CC) $(CFLAGS) test_replay.c shot.c -o $@ $(LDFLAGS)

test_fuzz: test_fuzz.c $(PIRR_ROOT)/fuzz/fuzz.c $(PIRR_ROOT)/fuzz/credibility.c $(PIRR_ROOT)/fuzz/fuzz.h $(REPLAY_LIB)
	$(CC) $(CFLAGS) test_fuzz.c $(PIRR_ROOT)/fuzz/fuzz.c $(PIRR_ROOT)/fuzz/credibility.c -o $@ $(LDFLAGS)

$(REPLAY_LIB): FORCE
	$(MAKE) -C $(REPLAY_DIR)

.for t in $(TST_APP)
$(t): $(t).c $(PIRR_ROOT)/src/app/tiles.c $(PIRR_ROOT)/src/app/render.c \
	$(PIRR_ROOT)/src/app/tiles.h $(PIRR_ROOT)/src/app/render.h $(PIRR_ROOT)/src/app/palette.h \
	$(PIRR_ROOT)/src/app/sprite.h $(CORE_LIB) $(PXL_DIR)/libpxl.a
	$(CC) $(CFLAGS) $(t).c $(PIRR_ROOT)/src/app/tiles.c $(PIRR_ROOT)/src/app/render.c -o $@ \
		$(LDFLAGS) -L$(PXL_DIR) -lpxl
.endfor


GOLDEN != ls golden/*.log 2>/dev/null

golden: $(PIRR_ROOT)/pirr-cli
	@for j in $(GOLDEN); do \
		got=$$(MALLOC_OPTIONS='$(MALLOC_OPTIONS)' $(PIRR_ROOT)/pirr-cli --hash-only $$j); \
		want=$$(sed -n 's/^# hash //p' $$j); \
		if [ "$$got" != "$$want" ]; then \
			echo "GOLDEN FAIL $$j: got $$got want $$want"; exit 1; \
		fi; \
	done


lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) *.c

# The lib has no rule here: always delegate to the parent make, which
# rebuilds it only when missing or stale (pirr FORCE pattern).
.PHONY: FORCE
FORCE:
.PHONY: FORCE

$(CORE_LIB): FORCE
	$(MAKE) -C $(CORE_DIR)

$(PIRR_ROOT)/pirr-cli: FORCE
	$(MAKE) -C $(PIRR_ROOT)/src/cli

$(PXL_DIR)/libpxl.a: FORCE
	$(MAKE) -C $(PXL_DIR)

clean:
	rm -f $(TST)

.PHONY: all golden lint clean
