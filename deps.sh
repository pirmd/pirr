#!/bin/sh
# deps.sh - stamp the tracked DEPS file (repo root) with the rlk/pxl
# commits in use.
#
# On rewrite, stderr names the libs that moved since the tracked stamp.
#
# usage: sh deps.sh
# env:   RLK_DIR=<dir> PXL_DIR=<dir>   dep checkouts (default ../rlk, ../pxl)
# exit:  0 ok, 2 a dependency is not a git checkout
set -eu

ROOT=$(CDPATH='' cd "$(dirname "$0")" && pwd)   # repo root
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

# Soft feedback when a lib moved since the tracked stamp (rc stays 0:
# the byte-exact oracles are the gate, DEPS is provenance only).
if [ -f "$ROOT/DEPS" ]; then
	while IFS= read -r new; do
		name=${new%% *}; cur=${new#* }
		old=$(sed -n "s/^$name //p" "$ROOT/DEPS")
		[ "$old" = "$cur" ] || printf 'deps: %s %s -> %s\n' "$name" "$old" "$cur" >&2
	done <<EOF
$stamp
EOF
fi

printf '%s\n' "$stamp" > "$ROOT/DEPS"
