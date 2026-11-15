#!/bin/sh
# deps.sh - stamp the tracked DEPS file with the rlk/pxl commits the oracle
# reports (test/fuzz/report.json, test/worldcheck/report.json) were built
# against; "dirty" flags an uncommitted dependency tree. check.sh runs it
# after fuzz + worldcheck; after a manual oracle rerun: sh deps.sh
#
# usage: sh deps.sh
# env:   RLK_DIR=<dir> PXL_DIR=<dir>   dep checkouts (default ../rlk, ../pxl)
# exit:  0 ok, 2 a dependency is not a git checkout
set -eu

ROOT=$(CDPATH='' cd "$(dirname "$0")" && pwd)
RLK_DIR=${RLK_DIR:-$ROOT/../rlk}
PXL_DIR=${PXL_DIR:-$ROOT/../pxl}

die() { printf 'deps: %s\n' "$1" >&2; exit 2; }

# $1=dir $2=name -> "name <full-commit-sha>[ dirty]" (lock-file style)
dep() {
	commit=$(git -C "$1" rev-parse HEAD 2>/dev/null) \
		|| die "$2 ($1) is not a git checkout"
	dirty=""
	if [ -n "$(git -C "$1" status --porcelain)" ]; then
		dirty=" dirty"
	fi
	printf '%s %s%s\n' "$2" "$commit" "$dirty"
}

stamp="$(dep "$RLK_DIR" rlk; dep "$PXL_DIR" pxl)"
printf '%s\n' "$stamp" > "$ROOT/DEPS"
