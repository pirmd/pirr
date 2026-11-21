# Requires bmake (NetBSD make).
# Shared defaults read by each Makefile of pirr repo modules.
#
# Include order contract: config.mk first, then this file, so a RLK_DIR /
# PXL_DIR set in config.mk or on the command line wins over the ?= below.

# Repo root: each module Makefile sets ROOT before including this file
# (src/<mod>: ../.., test: ..); at the repo root it defaults to .CURDIR.
ROOT ?= ${.CURDIR}

# Component locations, relative to the repo root. External deps are
# overridable (?=); the core lib path is derived (=), fixed by the layout.
RLK_DIR ?= $(ROOT)/../rlk
PXL_DIR ?= $(ROOT)/../pxl
CORE_DIR = $(ROOT)/src/core
CORE_LIB = $(CORE_DIR)/libpirr-core.a

# Lint flags for every module.
CFLAGS_LINT ?= -Wall -Wextra -Wpedantic -Wshadow -Wvla -Wwrite-strings \
	-Wold-style-definition -Wconversion
CFLAGS_LINT += $(CFLAGS_LINT_LOCAL) # developer-local extras (config.mk)

# Sanitizer flags, appended to CFLAGS.
CFLAGS_SAN ?=

# Compiler and default flags, common to every pirr Makefile. Include order
# contract (see above): config.mk first, then this file, so a CC / CFLAGS set
# in config.mk or on the command line wins over the ?= below. Each module
# appends its own -I paths and the sanitizer slot after including this file.
CC     ?= cc
CFLAGS ?= -O0 -g
CFLAGS += -std=c99 -Wall -Wextra # Mandatory flags
