# Requires bmake (NetBSD make).

PIRR_DIR ?= .

# External deps: rlk (chunk worldgen, linked by core) and pxl (display/input,
# linked by app only). Defaults: sibling checkouts in devel/.
RLK_DIR ?= $(PIRR_DIR)/../rlk
PXL_DIR ?= $(PIRR_DIR)/../pxl

# rlk flags, defined here rather than by including rlk's Makefile.inc:
# core must stay free of any display/backend-side configuration, and rlk's
# Makefile.inc would redefine CFLAGS_LINT with rlk's own set.
RLK_CFLAGS = -I$(RLK_DIR) -ffp-contract=off
RLK_LDLIBS = -L$(RLK_DIR) -lrlk -lm

# Determinism contract: no -ffast-math, no implicit FMA.
PIRR_CFLAGS = -ffp-contract=off

# Shared lint flags, used by every module.
# Developer-local extras: CFLAGS_LINT_LOCAL (see config.mk.example).
CFLAGS_LINT  = -Wall -Wextra
CFLAGS_LINT += -Wpedantic -Wshadow -Wvla
CFLAGS_LINT += -Wwrite-strings -Wold-style-definition
CFLAGS_LINT += -Wconversion
CFLAGS_LINT += $(CFLAGS_LINT_LOCAL)

# Core headers, for test header dependencies
PIRR_HDR = $(PIRR_DIR)/src/core/pirr.h $(PIRR_DIR)/src/core/action.h \
	$(PIRR_DIR)/src/core/world.h $(PIRR_DIR)/src/core/sim.h
