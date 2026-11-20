# Development

## Commands

- make            build pirr + headless at the repo root
- make test       run the unit tests and replay the golden journals
                  (the quick local loop)
- make lint       shellcheck the scripts and lint the C code
- make fuzz       seed-sweep oracle gate over the tracked reports in
                  test/fuzz/ (defaults N=1000 and M=64 seeds:
                  make fuzz N=.. M=..)
- make check      full gate: lint + test + fuzz, then the DEPS stamp;
                  from a fresh checkout: make clean clean-deps check
- make deps       re-stamp DEPS with the rlk/pxl commits the oracles were
                  built against (provenance, not a gate)
- make clean      remove the pirr objects; make clean-deps also cleans
                  ../rlk and ../pxl

headless CLI (the full flag list is in src/headless/main.c):
./headless [--seed N] [--steps K] [--report-json out|-] [--hash-only]
           [--save f] [--load f] [journal]     (no journal = stdin)
--seed may be omitted when the journal carries a "# seed N" line.

## Oracles

Golden replays. Each test/golden/*.journal is one self-contained case: a
"# seed N" and a "# hash H" header (comment lines, ignored by the parser)
carry the seed and the expected final state hash. make test replays each
journal and byte-compares the hash. A changed hash means a mechanics
change, and it is never silent. When the change is intended (sim_apply,
action format, worldgen), bump the journal magic and re-record the
"# hash" lines in the same commit:
  for j in test/golden/*.journal; do
    h=$(./headless --hash-only "$j")
    sed "s/^# hash .*/# hash $h/" "$j" > "$j.new" && mv "$j.new" "$j"
  done

Fuzz. Each script prints a bit-deterministic JSON report on stdout (no
transcendental libm in the metrics path), and make byte-compares it with
the tracked report: rc=1 on any diff.

- test/fuzz-robustness.sh N runs N seeds for 256 steps of a deterministic
  policy. It gates on crashes, unplayable spawns (no water in the spawn
  window) and invariant violations.
- test/fuzz-credibility.sh M runs M seeds at init state. It fails hard when
  a seed reports credibility_ok=false (domain and playability of the
  window metrics). The report diff tracks worldgen drift: fractions,
  entropy, Moran, walkable components.

To re-record the reports after an intentional worldgen change, redirect the
script output and review the git diff:
  sh test/fuzz-robustness.sh 1000 > test/fuzz/robustness.json
  sh test/fuzz-credibility.sh 64   > test/fuzz/credibility.json
Run make deps in the same commit.

Sanitizer gate. make clean clean-deps check CFLAGS_SAN='-fsanitize=...'
(the full flag set is in config.mk.example). Normal builds stay
uninstrumented, and golden hashes must not move: sanitizers do not change
FP semantics. On OpenBSD, tests run with MALLOC_OPTIONS=SCFGJRU (set in
test/Makefile; no-op on glibc).

## Debugging a golden mismatch

Replay one golden (the journal carries its seed):
  ./headless test/golden/x.journal

Pass --report-json - for the per-checkpoint hashes. Then bisect the
journal: truncate it at step k (keep the magic line), replay, and compare
hashes. The first divergent checkpoint localizes the bad action. A fuzz
journal is self-contained too:
  sh test/fuzz-robustness.sh journal SEED [STEPS] > /tmp/j && ./headless /tmp/j

## Devlog captures

./pirr --seed N --journal F --frames K --shots-dir D writes P6 PPM frames
offscreen, with no display.
