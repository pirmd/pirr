# Requires bmake (NetBSD make).
# Shared defaults read by each Makefile of pirr repo modules.

PIRR_ROOT ?= ${.CURDIR}

# Component locations, relative to the repo root. External deps are
# overridable (?=); the core lib path is derived (=), fixed by the layout.
RLK_DIR ?= $(PIRR_ROOT)/../rlk
PXL_DIR ?= $(PIRR_ROOT)/../pxl
CORE_DIR = $(PIRR_ROOT)/src/core
CORE_LIB = $(CORE_DIR)/libpirr-core.a
REPLAY_DIR = $(PIRR_ROOT)/src/replay
REPLAY_LIB = $(REPLAY_DIR)/libpirr-replay.a

# Lint flags for every module
CFLAGS_LINT ?= -Wall -Wextra -Wpedantic -Wshadow -Wvla -Wwrite-strings \
	-Wold-style-definition -Wconversion
# Developer-local extras lint flags
CFLAGS_LINT += $(CFLAGS_LINT_LOCAL)

# Sanitizer flags, appended to CFLAGS.
CFLAGS_SAN ?=

# Compiler and default flags
CC     ?= cc
CFLAGS ?= -O0 -g

# Mandatory flags
CFLAGS += -std=c99 -Wall -Wextra
