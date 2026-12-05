# Development

## Commands

- make            build pirr + pirr-cli at the repo root
- make test       run the unit tests and replay the golden action logs
                  (the quick local loop)
- make lint       shellcheck the scripts and lint the C code
- make fuzz       seed-sweep oracle gate over the tracked reports in
                  fuzz/ (defaults N=1000 and M=64 seeds:
                  make fuzz N=.. M=..)
- make check      full gate: lint + test + fuzz, then the DEPS stamp;
                  from a fresh checkout: make clean clean-deps check
- make deps       re-stamp DEPS with the rlk/pxl commits the oracles were
                  built against (provenance, not a gate)
- make clean      remove the pirr objects; make clean-deps also cleans
                  ../rlk and ../pxl

pirr-cli CLI (the full flag list is in src/cli/main.c):
./pirr-cli [--seed N] [--steps K] [--report-json out|-] [--hash-only]
           [--save f] [--load f] [log]         (no log = stdin)
./pirr-cli verify [log]    seek-vs-direct hash check over the replay engine
./pirr-cli dump K [log]    state at step K (pos, tile, needs, hash, ...)
./pirr-cli map K R [log]   ASCII map radius R around the player at step K
./pirr-cli stop COND [log] replay until COND holds (rc 1 if never)
./pirr-cli bisect COND [log] first step where COND holds, O(log n) seeks
./pirr-cli fork K IN OUT [ACT...]  OUT = "-" writes the fork on stdout
  COND: dead | hash != 0xH | tile = NAME | NEED < X (thirst/hunger/...)
--seed may be omitted when the log carries a "# seed N" line.

## File formats

pirr reads and writes a few files. Each format is specified in one place
only; this list says where.

- Action log (text, magic "pirr-action-log v9", LF line endings): grammar
  and version history in src/core/action_log.h. Replayed by pirr-cli and
  by pirr --log, produced by the fuzz scripts, kept as golden replays in
  test/golden/.
- Save (binary, native-endian, same-machine only, not portable): "PSIM" v6
  sim section, then the rlk world section and a "PSUM" v1 chunk summary
  section. Contract in src/core/sim.h and src/core/world.h, used by
  pirr-cli --save/--load.
- Shots: P6 PPM images (standard format), written by pirr --shots-dir.
- Reports: JSON, CSV and text summaries on stdout (standard formats),
  written by pirr-cli --report-json / --report-csv.
- DEPS: provenance stamp of the rlk/pxl commits the tracked oracles were
  built against, refreshed by make deps.

## Oracles

Golden replays. Each test/golden/*.log is one self-contained case: a
"# seed N" and a "# hash H" header (comment lines, ignored by the parser)
carry the seed and the expected final state hash. make test replays each
log and byte-compares the hash. A changed hash means a mechanics
change, and it is never silent. When the change is intended (sim_apply,
action format, worldgen), bump the action log magic and re-record the
"# hash" lines in the same commit:
  for j in test/golden/*.log; do
    h=$(./pirr-cli --hash-only "$j")
    sed "s/^# hash .*/# hash $h/" "$j" > "$j.new" && mv "$j.new" "$j"
  done

Fuzz. Each script prints a bit-deterministic JSON report on stdout (no
transcendental libm in the metrics path), and make byte-compares it with
the tracked report: rc=1 on any diff.

- fuzz-robustness.sh N runs N seeds for 256 steps of a deterministic
  policy. It gates on crashes, unplayable spawns (no water in the spawn
  window) and invariant violations.
- fuzz-credibility.sh M runs M seeds at init state. It fails hard when
  a seed reports credibility_ok=false (domain and playability of the
  window metrics). The report diff tracks worldgen drift: fractions,
  entropy, Moran, walkable components.

To re-record the reports after an intentional worldgen change, redirect the
script output and review the git diff:
  sh fuzz-robustness.sh 1000 > fuzz/robustness.json
  sh fuzz-credibility.sh 64   > fuzz/credibility.json
Run make deps in the same commit.

Sanitizer gate. make clean clean-deps check CFLAGS_SAN='-fsanitize=...'
(the full flag set is in config.mk.example). Normal builds stay
uninstrumented, and golden hashes must not move: sanitizers do not change
FP semantics. On OpenBSD, tests run with MALLOC_OPTIONS=SCFGJRU (set in
test/Makefile and fuzz/Makefile; no-op on glibc).

## Debugging a golden mismatch

Replay one golden (the log carries its seed):
  ./pirr-cli test/golden/x.log

Pass --report-json - for the per-checkpoint hashes. Then bisect the
log: truncate it at step k (keep the magic line), replay, and compare
hashes. The first divergent checkpoint localizes the bad action. A fuzz
log is self-contained too:
  sh fuzz-robustness.sh log SEED [STEPS] > /tmp/j.log && ./pirr-cli /tmp/j.log

## Devlog captures

./pirr --seed N --log F --frames K --shots-dir /tmp/pirr-shots writes P6 PPM
frames offscreen, with no display. The shots dir is a scratch dir outside
the repo (ephemeral, regenerable): nothing in the repo is gitignored for it.
