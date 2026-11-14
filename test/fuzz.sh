#!/bin/sh
# fuzz.sh - fuzz seeds 1..N with a deterministic policy (walk, 10% wait,
# 5% place); JSON report on stdout, summary on stderr
#
# usage:
#   sh test/fuzz.sh [N]       fuzz seeds 1..N (default 1000), JSON report on
#                             stdout; `make fuzz` redirects it to the tracked
#                             test/fuzz/report.json (non-regression oracle)
#   sh test/fuzz.sh 100       quick check on stdout, report file untouched
#   sh test/fuzz.sh journal S [K]  print seed S's journal (K steps, default
#                             $FUZZ_STEPS/256) to replay one report item:
#                               sh test/fuzz.sh journal S | ./headless --seed S
# env:   FUZZ_STEPS=256  HEADLESS=<repo>/headless
# exit:  0 ok, 1 crash (report still printed), 2 usage error
set -eu

STEPS=${FUZZ_STEPS:-256}
ROOT=$(CDPATH='' cd "$(dirname "$0")/.." && pwd)
HEADLESS=${HEADLESS:-$ROOT/headless}

die() { printf 'fuzz: %s\n' "$1" >&2; exit 2; }

# $1=seed $2=steps -> journal on stdout (Park-Miller LCG, exact in doubles)
gen_journal() {
	awk -v seed="$1" -v steps="$2" 'BEGIN {
		s = (seed * 2654435761) % 2147483647
		if (s <= 0) s += 2147483646
		print "pirr-journal v3"
		for (i = 0; i < steps; i++) {
			s = (16807 * s) % 2147483647
			r = s / 2147483647
			if (r < 0.10) { print "wait"; continue }
			if (r < 0.15) { print "place"; continue }
			s = (16807 * s) % 2147483647
			print "move " substr("NESW", int((s / 2147483647) * 4) + 1, 1)
		}
	}'
}

# --- MAIN ---
if [ "${1:-}" = "journal" ]; then
	[ $# -ge 2 ] || die "usage: test/fuzz.sh journal SEED [STEPS]"
	gen_journal "$2" "${3:-$STEPS}"
	exit 0
fi

N=${1:-1000}
case $N in *[!0-9]*|'') die "N must be a positive integer" ;; esac

crashes=""; unplayable=""; inv=""; nc=0; nu=0; nv=0
i=1
while [ "$i" -le "$N" ]; do
	rc=0
	out=$(gen_journal "$i" "$STEPS" | "$HEADLESS" --seed "$i") || rc=$?
	if [ "$rc" -ne 0 ]; then
		crashes="$crashes${crashes:+,} {\"seed\": $i, \"detail\": \"headless rc=$rc\"}"
		nc=$((nc+1))
	else
		printf '%s\n' "$out" | grep -q '^invariants entities_inside_window ok$' \
			|| { inv="$inv${inv:+,} {\"seed\": $i, \"detail\": \"entities_inside_window false\"}"; nv=$((nv+1)); }
		water=$(printf '%s\n' "$out" | sed -n 's/^water \([0-9]*\)$/\1/p')
		[ "$water" = "0" ] && { unplayable="$unplayable${unplayable:+,} {\"seed\": $i, \"detail\": \"no water in spawn window\"}"; nu=$((nu+1)); }
	fi
	i=$((i + 1))
done

cat <<EOF
{
  "format": "pirr-fuzz v1",
  "seeds": $N, "steps_per_seed": $STEPS,
  "policy": "park-miller lcg walk (10% wait, 5% place), journal v3 (repro: sh test/fuzz.sh journal SEED)",
  "summary": {"crashes": $nc, "unplayable": $nu, "invariant_violations": $nv, "balance_anomalies": 0},
  "crashes": [$crashes],
  "unplayable": [$unplayable],
  "invariant_violations": [$inv],
  "balance_anomalies": []
}
EOF

printf 'fuzz: %d seeds x %d steps: crashes=%d unplayable=%d invariant_violations=%d balance_anomalies=0\n' \
	"$N" "$STEPS" "$nc" "$nu" "$nv" >&2
[ "$nc" -eq 0 ] || exit 1
