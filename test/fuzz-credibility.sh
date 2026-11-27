#!/bin/sh
# fuzz-credibility.sh - credibility of the generated worlds over seeds 1..N.
# One objective, two views of the same oracle:
#   runs[]       per-seed window metrics on the spawn window, hard-gated by
#                pirr_metrics_plausible (credibility_ok), byte-compared
#   quantiles{}  distribution survey of the same metrics over a W-window grid
#                around each spawn (min/p5/med/p95/max + center_in_largest
#                rate) -- the readable golden that spots distribution drift
# Robustness of the sim under an action policy is fuzz-robustness.sh.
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
W=9   # surveyed windows per seed (side x side grid around the spawn)

NEW=$(mktemp /tmp/pirr-fuzz-credibility.XXXXXX) || exit 1
CSV=$(mktemp /tmp/pirr-fuzz-credibility.XXXXXX) || exit 1
trap 'rm -f "$NEW" "$CSV"' EXIT

hv=''
hv_seeds=''
nhv=0
{
printf '{\n  "format": "pirr-fuzz-credibility v5",\n  "seeds": %d,\n  "windows": %d,\n  "runs": [\n' "$N" "$W"
i=1
while [ "$i" -le "$N" ]; do
	# Init state = empty action log: only the header line (must match
	# PIRR_ACTION_LOG_MAGIC in core / gen_log in fuzz-robustness.sh), piped on
	# stdin -- headless reads the action log from stdin when no file is given.
	# --report-json - : JSON alone on stdout, the plain summary is suppressed.
	if ! out=$(printf 'pirr-action-log v9\n' | "$HEADLESS" --seed "$i" --report-json -); then
		printf 'fuzz-credibility: seed %d headless failed\n' "$i" >&2
		exit 1
	fi
	if printf '%s\n' "$out" | grep -q '"credibility_ok": false'; then
		hv="$hv${hv:+,} {\"seed\": $i}"
		hv_seeds="$hv_seeds $i"
		nhv=$((nhv + 1))
	fi
	# Distribution survey: same seed and action log, one CSV line per surveyed
	# window (headless repeats the header line; dropped by the awk below).
	if ! printf 'pirr-action-log v9\n' | "$HEADLESS" --seed "$i" --report-csv - --windows "$W" >>"$CSV"; then
		printf 'fuzz-credibility: seed %d headless failed (csv)\n' "$i" >&2
		exit 1
	fi
	# Indent the per-seed report; drop the hash fields (16-hex hashes live
	# in test/golden/ only, not in tracked reports).
	printf '%s\n' "$out" | sed -e '/^  "hash":/d' -e '/"checkpoints": \[/,/^  \],$/d' -e 's/^/    /'
	[ "$i" -lt "$N" ] && printf ',\n'
	i=$((i + 1))
done
printf '  ],\n  "quantiles": {\n'
# One CSV data line per surveyed window. Column order must match the
# --report-csv header in src/headless/main.c; column 2 is the window index.
# Pure order statistics over the bit-stable metrics -- no libm.
awk -F, '
NR == 1 { for (c = 3; c <= NF; c++) name[c] = $c; next }
$1 == "seed" { next }
{
	ns++
	for (c = 3; c <= NF; c++) {
		v[c, ++n[c]] = $c
		sum[c] += $c
	}
}
END {
	for (c = 3; c <= NF; c++) {          # insertion sort per column
		m = n[c]
		for (i = 2; i <= m; i++) {
			t = v[c, i]; j = i - 1
			while (j >= 1 && v[c, j] + 0 > t + 0) {
				v[c, j + 1] = v[c, j]; j--
			}
			v[c, j + 1] = t
		}
	}
	for (c = 3; c <= NF; c++) {
		m = n[c]
		p5 = int(0.05 * m) + 1
		med = int((m + 1) / 2)
		p95 = int(0.95 * m) + 1
		if (name[c] == "center_in_largest")
			printf "    \"%s_rate\": %.6f", name[c], sum[c] / ns
		else {
			fmt = (name[c] ~ /^(n_patches|speckle_tiles|n_comp|largest)$/) ? "%d" : "%.6f"
			printf "    \"%s\": {\"min\": " fmt ", \"p5\": " fmt ", \"med\": " fmt ", \"p95\": " fmt ", \"max\": " fmt "}", name[c], v[c, 1] + 0, v[c, p5] + 0, v[c, med] + 0, v[c, p95] + 0, v[c, m] + 0
		}
		if (c < NF) printf ","
		printf "\n"
	}
}' "$CSV"
printf '  },\n  "hard_violations": [%s]\n}\n' "$hv"
} > "$NEW"
cat "$NEW"

[ "$nhv" -eq 0 ] || { printf 'fuzz-credibility: credibility_ok=false on seeds:%s\n' "$hv_seeds" >&2; exit 1; }
if [ -n "$REF" ] && [ -f "$REF" ] \
	&& [ "$(sed -n 's/.*"seeds": \([0-9]*\).*/\1/p' "$REF" | head -1)" = "$N" ]; then
	cmp "$REF" "$NEW" >&2 \
		|| { printf 'fuzz-credibility: report differs from %s\n' "$REF" >&2; exit 1; }
fi
