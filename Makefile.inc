# Requires bmake (NetBSD make).
# Shared defaults read by each Makefile of pirr repo modules.

PIRR_ROOT ?= ${.CURDIR}

# External deps overridable
RLK_DIR ?= $(PIRR_ROOT)/../rlk
PXL_DIR ?= $(PIRR_ROOT)/../pxl

# Core/replay paths fixed by the repo layout
CORE_DIR = $(PIRR_ROOT)/src/core
CORE_LIB = $(CORE_DIR)/libpirr-core.a
REPLAY_DIR = $(PIRR_ROOT)/src/replay
REPLAY_LIB = $(REPLAY_DIR)/libpirr-replay.a

CFLAGS_LINT ?= -Wall -Wextra -Wpedantic -Wshadow -Wvla -Wwrite-strings \
	-Wold-style-definition -Wconversion
CFLAGS_LINT += $(CFLAGS_LINT_LOCAL)

# Appended to CFLAGS in each module.
CFLAGS_SAN ?=

CC ?= cc

# DBG is bmake's sys.mk convention (CFLAGS?= ${DBG}); a command-line DBG/CFLAGS
# still wins. No -DNDEBUG: asserts stay live.
DBG = -O2 -g

CFLAGS += -std=c99 -Wall -Wextra
