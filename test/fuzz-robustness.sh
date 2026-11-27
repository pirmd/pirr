#!/bin/sh
# fuzz-robustness.sh - fuzz seeds 1..N with a deterministic policy (walk in
# 8 directions, 10% wait, 2% rest, 1% sleep, 5% place, 1% clean); JSON report
# on stdout, problems named on stderr only
#
# usage:
#   sh test/fuzz-robustness.sh [N]   fuzz seeds 1..N (default 1000), JSON report on
#                             stdout (redirect to record a new oracle:
#                             sh test/fuzz-robustness.sh 1000 > test/fuzz/robustness.json)
#   sh test/fuzz-robustness.sh log S [K]      print seed S's action log (K steps, default
#                             $FUZZ_STEPS/256); it replays standalone:
#                             sh test/fuzz-robustness.sh log S > j.log && ./headless j.log
# env:   FUZZ_STEPS=256  HEADLESS=<repo>/headless  REF=<previous report.json>
#          REF: byte-compare the fresh report against it (skipped silently when
#          its "seeds" != N); any diff -> exit 1
# exit:  0 ok (stderr silent), 1 crash or report drift, 2 usage error
set -eu

STEPS=${FUZZ_STEPS:-256}
ROOT=$(CDPATH='' cd "$(dirname "$0")/.." && pwd)
HEADLESS=${HEADLESS:-$ROOT/headless}

die() { printf 'fuzz-robustness: %s\n' "$1" >&2; exit 2; }

# $1=seed $2=steps -> action log on stdout (Park-Miller LCG, exact in doubles)
gen_log() {
	awk -v seed="$1" -v steps="$2" 'BEGIN {
		s = (seed * 2654435761) % 2147483647
		if (s <= 0) s += 2147483646
		print "pirr-action-log v9"
		print "# seed " seed
		split("N E S W NE NW SE SW", d, " ")
		for (i = 0; i < steps; i++) {
			s = (16807 * s) % 2147483647
			r = s / 2147483647
			if (r < 0.10) { print "wait"; continue }
			if (r < 0.12) { print "rest"; continue }
			if (r < 0.13) { print "sleep"; continue }
			if (r < 0.18) { print "place"; continue }
			if (r < 0.19) { print "clean"; continue }
			s = (16807 * s) % 2147483647
			print "move " d[int((s / 2147483647) * 8) + 1]
		}
	}'
}

# --- MAIN ---
if [ "${1:-}" = "log" ]; then
	[ $# -ge 2 ] || die "usage: test/fuzz-robustness.sh log SEED [STEPS]"
	gen_log "$2" "${3:-$STEPS}"
	exit 0
fi

N=${1:-1000}
case $N in *[!0-9]*|'') die "N must be a positive integer" ;; esac
REF=${REF:-}

NEW=$(mktemp /tmp/pirr-fuzz-robustness.XXXXXX) || exit 1
trap 'rm -f "$NEW"' EXIT

crashes=""; unplayable=""; inv=""; nc=0; nu=0; nv=0
crash_seeds=""; unplay_seeds=""; inv_seeds=""
i=1
while [ "$i" -le "$N" ]; do
	rc=0
	out=$(gen_log "$i" "$STEPS" | "$HEADLESS" --seed "$i") || rc=$?
	if [ "$rc" -ne 0 ]; then
		crashes="$crashes${crashes:+,} {\"seed\": $i, \"detail\": \"headless rc=$rc\"}"
		crash_seeds="$crash_seeds $i"
		nc=$((nc+1))
	else
		printf '%s\n' "$out" | grep -q '^invariants entities_inside_window ok$' \
			|| { inv="$inv${inv:+,} {\"seed\": $i, \"detail\": \"entities_inside_window false\"}"; inv_seeds="$inv_seeds $i"; nv=$((nv+1)); }
		printf '%s\n' "$out" | grep -q '^invariants clock_cost_sum ok$' \
			|| { inv="$inv${inv:+,} {\"seed\": $i, \"detail\": \"clock_cost_sum false\"}"; inv_seeds="$inv_seeds $i"; nv=$((nv+1)); }
		printf '%s\n' "$out" | grep -q '^invariants needs_in_bounds ok$' \
			|| { inv="$inv${inv:+,} {\"seed\": $i, \"detail\": \"needs_in_bounds false\"}"; inv_seeds="$inv_seeds $i"; nv=$((nv+1)); }
		water=$(printf '%s\n' "$out" | sed -n 's/^water \([0-9]*\)$/\1/p')
		[ "$water" = "0" ] && { unplayable="$unplayable${unplayable:+,} {\"seed\": $i, \"detail\": \"no water in spawn window\"}"; unplay_seeds="$unplay_seeds $i"; nu=$((nu+1)); }
	fi
	i=$((i + 1))
done

{
cat <<EOF
{
  "format": "pirr-fuzz-robustness v1",
  "seeds": $N, "steps_per_seed": $STEPS,
  "policy": "park-miller lcg walk 8 directions (10% wait, 2% rest, 1% sleep, 5% place, 1% clean), action log v9 (repro: sh test/fuzz-robustness.sh log SEED)",
  "summary": {"crashes": $nc, "unplayable": $nu, "invariant_violations": $nv, "balance_anomalies": 0},
  "crashes": [$crashes],
  "unplayable": [$unplayable],
  "invariant_violations": [$inv],
  "balance_anomalies": []
}
EOF
} > "$NEW"
cat "$NEW"

[ "$nc" -gt 0 ] && printf 'fuzz-robustness: crashes on seeds:%s\n' "$crash_seeds" >&2
[ "$nu" -gt 0 ] && printf 'fuzz-robustness: unplayable (no water in spawn window) on seeds:%s\n' "$unplay_seeds" >&2
[ "$nv" -gt 0 ] && printf 'fuzz-robustness: invariant_violations on seeds:%s\n' "$inv_seeds" >&2

if [ -n "$REF" ] && [ -f "$REF" ] \
	&& [ "$(sed -n 's/.*"seeds": \([0-9]*\).*/\1/p' "$REF" | head -1)" = "$N" ]; then
	cmp "$REF" "$NEW" >&2 \
		|| { printf 'fuzz-robustness: report differs from %s\n' "$REF" >&2; exit 1; }
fi
[ "$nc" -eq 0 ] || exit 1
