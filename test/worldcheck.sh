#!/bin/sh
# worldcheck.sh - credibility check of the generated worlds: one headless
# report per seed (init state, empty journal) for seeds 1..N, as a JSON
# array on stdout. The report carries the window metrics (fractions,
# entropy/edge/patches/LZSS, per-field Moran, walkable components) that
# say whether a world is calibrated and credible enough (varied, connected,
# playable). `make worldcheck` redirects it to the tracked
# test/worldcheck/report.json; the git diff of that file at commit time is
# the non-regression oracle on worldgen changes (same role as the fuzz
# report, reviewed by hand). Never compares with a previous run itself.
#
# usage: sh test/worldcheck.sh [N]   check seeds 1..N (default 64)
# env:   HEADLESS=<repo>/headless
# exit:  0 ok, 1 a headless run failed, 2 usage error
set -eu

ROOT=$(CDPATH='' cd "$(dirname "$0")/.." && pwd)
HEADLESS=${HEADLESS:-$ROOT/headless}

N=${1:-64}
case $N in *[!0-9]*|'') printf 'worldcheck: N must be a positive integer\n' >&2; exit 2 ;; esac

TMP=$(mktemp -d /tmp/pirr-worldcheck.XXXXXX) || exit 1
trap 'rm -f "$TMP"/* 2>/dev/null; rmdir "$TMP" 2>/dev/null' EXIT

# Empty journal = header only (magic kept in one place, fuzz.sh's generator).
sh "$ROOT/test/fuzz.sh" journal 1 0 > "$TMP/journal"

printf '{\n  "format": "pirr-worldcheck v1",\n  "seeds": %d,\n  "runs": [\n' "$N"
i=1
first=1
while [ "$i" -le "$N" ]; do
	if ! "$HEADLESS" --seed "$i" --report-json "$TMP/r.json" "$TMP/journal" >/dev/null; then
		printf 'worldcheck: seed %d headless failed\n' "$i" >&2
		exit 1
	fi
	[ "$first" -eq 0 ] && printf ',\n'
	first=0
	# Indent the per-seed report; drop the hash fields (16-hex hashes live
	# in test/golden/ only, not in tracked reports).
	sed -e '/^  "hash":/d' -e '/"checkpoints": \[/,/^  \],$/d' -e 's/^/    /' \
		"$TMP/r.json"
	i=$((i + 1))
done
printf '  ]\n}\n'

printf 'worldcheck: %d seeds checked (init state)\n' "$N" >&2
