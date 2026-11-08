#!/bin/sh
# pirr - full check: lint + unit tests + golden replays, both pxl backends.
# Picks $MAKE if set, else make (BSD systems), else bmake.
# No display needed: tests run through the headless binary only.
set -e

if [ -z "$MAKE" ]; then
	if command -v make >/dev/null 2>&1; then
		MAKE=make
	elif command -v bmake >/dev/null 2>&1; then
		MAKE=bmake
	else
		echo "Error: neither make nor bmake found; set MAKE=/path/to/make" >&2
		exit 1
	fi
fi

echo "Linting..." >&2
"$MAKE" lint >/dev/null

echo "Testing default backend (x11)..." >&2
"$MAKE" clean >/dev/null
"$MAKE" test >/dev/null

echo "Testing sdl backend build..." >&2
"$MAKE" clean >/dev/null
PXL_BACKEND=sdl "$MAKE" >/dev/null
PXL_BACKEND=sdl "$MAKE" lint >/dev/null

echo "Restoring default build and testing..." >&2
"$MAKE" clean >/dev/null
"$MAKE" test >/dev/null

echo "OK" >&2
