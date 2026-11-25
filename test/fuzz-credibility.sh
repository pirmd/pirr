#!/bin/sh
# fuzz-credibility.sh - credibility check of the generated worlds (fractions,
# entropy/edge/patches/LZSS, per-field Moran, walkable components).
#
# usage: sh test/fuzz-credibility.sh [N]
#   check seeds 1..N (default 64), report on stdout (redirect to record a new
#   oracle: sh test/fuzz-credibility.sh 64 > test/fuzz/credibility.json).
# env:   HEADLESS=<repo>/headless  REF=<previous report.json>
#          REF: byte-exact compare of the fresh report against it -- metrics are
#          bit-deterministic, any diff fails the run (skipped silently when its
#          "seeds" != N)
# exit:  0 ok (stderr silent), 1 headless failed / hard violation / report
#        drift (named on stderr), 2 usage error
set -eu

ROOT=$(CDPATH='' cd "$(dirname "$0")/.." && pwd)
HEADLESS=${HEADLESS:-$ROOT/headless}

N=${1:-64}
case $N in *[!0-9]*|'') printf 'fuzz-credibility: N must be a positive integer\n' >&2; exit 2 ;; esac
REF=${REF:-}

NEW=$(mktemp /tmp/pirr-fuzz-credibility.XXXXXX) || exit 1
trap 'rm -f "$NEW"' EXIT

{
printf '{\n  "format": "pirr-fuzz-credibility v2",\n  "seeds": %d,\n  "runs": [\n' "$N"
hv=''
hv_seeds=''
nhv=0
i=1
while [ "$i" -le "$N" ]; do
	# Init state = empty journal: only the header line (must match
	# PIRR_JOURNAL_MAGIC in core / gen_journal in fuzz-robustness.sh), piped on
	# stdin -- headless reads the journal from stdin when no file is given.
	# --report-json - : JSON alone on stdout, the plain summary is suppressed.
	if ! out=$(printf 'pirr-journal v4\n' | "$HEADLESS" --seed "$i" --report-json -); then
		printf 'fuzz-credibility: seed %d headless failed\n' "$i" >&2
		exit 1
	fi
	if printf '%s\n' "$out" | grep -q '"credibility_ok": false'; then
		hv="$hv${hv:+,} {\"seed\": $i}"
		hv_seeds="$hv_seeds $i"
		nhv=$((nhv + 1))
	fi
	# Indent the per-seed report; drop the hash fields (16-hex hashes live
	# in test/golden/ only, not in tracked reports).
	printf '%s\n' "$out" | sed -e '/^  "hash":/d' -e '/"checkpoints": \[/,/^  \],$/d' -e 's/^/    /'
	[ "$i" -lt "$N" ] && printf ',\n'
	i=$((i + 1))
done
printf '  ],\n  "hard_violations": [%s]\n}\n' "$hv"
} > "$NEW"
cat "$NEW"

[ "$nhv" -eq 0 ] || { printf 'fuzz-credibility: credibility_ok=false on seeds:%s\n' "$hv_seeds" >&2; exit 1; }
if [ -n "$REF" ] && [ -f "$REF" ] \
	&& [ "$(sed -n 's/.*"seeds": \([0-9]*\).*/\1/p' "$REF" | head -1)" = "$N" ]; then
	cmp "$REF" "$NEW" >&2 \
		|| { printf 'fuzz-credibility: report differs from %s\n' "$REF" >&2; exit 1; }
fi
