# pirr - unit tests + golden replays

TST = test_world test_sim test_metrics
APP_TST = test_app   # app-layer test: compiles src/app tiles.c+render.c, links libpxl

PIRR_DIR=..

-include $(PIRR_DIR)/config.mk
CC     ?= cc
CFLAGS ?= -O0 -g
# Mandatory flags: appended to whatever base came from sys.mk, the
# environment or config.mk -- they can never be lost.
CFLAGS += -std=c99 -Wall -Wextra

include $(PIRR_DIR)/Makefile.inc
# pxl flags/libs, for the app-layer test (test_app): header path for pxl.h,
# archive + backend libs at link. Its CFLAGS_LINT content is identical to
# ours, no clash.
.include "$(PXL_DIR)/Makefile.inc"

CFLAGS  += $(RLK_CFLAGS) $(PIRR_CFLAGS) $(PXL_CFLAGS) -I$(PIRR_DIR)/src/core -I$(PIRR_DIR)/src/app
LDFLAGS += -L$(PIRR_DIR)/src/core -lpirr-core $(RLK_LDLIBS)

GOLDEN != ls golden/*.journal 2>/dev/null

all: $(TST) $(APP_TST)
	@for t in $(TST) $(APP_TST); do \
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

# Headless app test: offscreen pxl canvas over a plain pixel buffer.
test_app: test_app.c $(PIRR_DIR)/src/app/tiles.c $(PIRR_DIR)/src/app/render.c \
	$(PIRR_DIR)/src/app/tiles.h $(PIRR_DIR)/src/app/render.h \
	$(PIRR_DIR)/src/app/palette.h $(PIRR_DIR)/src/app/sprite.h \
	$(PIRR_DIR)/src/core/libpirr-core.a $(PXL_DIR)/libpxl.a
	$(CC) $(CFLAGS) test_app.c $(PIRR_DIR)/src/app/tiles.c \
		$(PIRR_DIR)/src/app/render.c -o $@ $(LDFLAGS) $(PXL_LDLIBS)

${TST} $(APP_TST): $(PIRR_HDR)

.PHONY: FORCE
FORCE:

$(PIRR_DIR)/src/core/libpirr-core.a: FORCE
	$(MAKE) -C $(PIRR_DIR)/src/core

$(PIRR_DIR)/headless: FORCE
	$(MAKE) -C $(PIRR_DIR)/src/headless

$(PXL_DIR)/libpxl.a: FORCE
	$(MAKE) -C $(PXL_DIR) PXL_BACKEND=$(PXL_BACKEND)

lint:
	$(CC) -Werror -fsyntax-only $(CFLAGS) $(CFLAGS_LINT) *.c

clean:
	rm -f $(TST) $(APP_TST)

.PHONY: all golden lint clean
