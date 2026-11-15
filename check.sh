#!/bin/sh
# pirr - full check: lint + unit tests + golden replays + fuzz + worldcheck,
# both pxl backends.
# Picks $MAKE if set, else make (BSD systems), else bmake.
set -e

if [ -z "$MAKE" ]; then
	if command -v make >/dev/null 2>&1; then
		MAKE='make'
	elif command -v bmake >/dev/null 2>&1; then
		MAKE='bmake'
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

echo "Fuzzing 1000 seeds (make fuzz -> test/fuzz/report.json)..." >&2
"$MAKE" fuzz >/dev/null

echo "World credibility check, 64 seeds (make worldcheck -> test/worldcheck/report.json)..." >&2
"$MAKE" worldcheck >/dev/null

echo "Stamping dependency commits (deps.sh -> DEPS)..." >&2
sh deps.sh

echo "OK" >&2
