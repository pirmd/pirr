# Development

The contributor reference: commands, file formats, oracles, debugging.

## Commands

- make            build pirr + pirr-cli at the repo root
- make test       run the unit tests and replay the golden action logs
- make lint       shellcheck the scripts and lint the C code
- make fuzz       seed-sweep oracle gate (commands and knobs: fuzz/README)
- make check      full gate: lint + test + fuzz, then the DEPS stamp
- make deps       re-stamp DEPS with the rlk/pxl commits
- make clean      remove the pirr objects; make clean-deps also cleans
                  rlk and pxl

## pirr-cli

Single-run CLI and log inspection over core and replay: plain replay
with report and state hash, dump and map at a step, stop on a
condition. Full usage and exit
codes: `pirr-cli -h` (source of truth: src/cli/main.c).

## Fuzz

fuzz/ owns the fuzz binaries (fuzz_log, fuzz_raw, fuzz_save,
fuzz_robustness, fuzz_credibility), the engine they share, its unit
tests, the AFL corpus and the tracked oracle reports in fuzz/golden/.
Commands, report contract and exit codes are in fuzz/README. The root
gate reaches fuzz/ through make fuzz.

Crash repro under gdb: rebuild sanitized first (CFLAGS_SAN on the
command line, so the rlk/pxl sub-makes are instrumented too via
MAKEFLAGS), bmake clean clean-deps check, then:
    gdb -batch -ex run -ex bt --args ./fuzz/fuzz_log < /tmp/a.log

## File formats

pirr reads and writes a few files. Each format is specified in one place
only; this list says where.

- Action log (text, magic "pirr-action-log v9" on the first line, LF
  line endings -- any CR byte is rejected as malformed): one action per
  line, a bare action word, "move DIR" (N E S W NE NW SE SW) or
  "eat INDEX"; blank lines and '#' comments are ignored, and one
  "# seed N" comment line (N unsigned decimal, required) carries the
  replay seed. Action words and costs: src/core/action.h. Replayed by
  pirr-cli and `pirr shots`,
  produced by fuzz_robustness log, kept as golden replays in test/golden/.
  Format history: v2 infinite chunked world, v3 `place`, v4 the action
  clock in seconds (lines unchanged), v5 `drink`, `take`, `cut`,
  `eat <index>` and the action arg field, v6 `rest` and `sleep`, v7
  `clean`, v8 diagonal moves, v9 the rename to action log and this
  magic (action lines unchanged throughout).
- Save (binary, little-endian via rlk serialize.h, portable): "PSIM" v8
  sim section, then the rlk world section and a "PSUM" v4 chunk summary
  section. Contract in src/core/sim.h and src/core/world.h, field
  layout at the writers (src/core/sim.c, src/core/world.c), exercised by
  the fuzz save-restore oracle and the core tests. Format history: v2
  the clock in seconds, v3 entity needs and wounds, v4 the inventory,
  v5 the dead flag, v6 the wound state machine and the death cause,
  v7 little-endian fields, v8 the state + severity wound pair.
- Shots: P6 PPM images (standard format), written by `pirr shots`.
- Reports: JSON on stdout (standard format), written by pirr-cli --json
  (single run, "pirr-report v5") and by fuzz_robustness/fuzz_credibility
  (mass "pirr-fuzz-*" reports, byte-stable,
  tracked in fuzz/golden/).
- DEPS: provenance stamp of the rlk/pxl commits the tracked oracles were
  built against, refreshed by make deps.

## Oracles

An oracle is a tracked reference output compared on every run; a diff
means a mechanics change, never silent.

Golden replays. Each test/golden/*.log is one self-contained case: a
"# seed N" and a "# hash H" header (comment lines, ignored by the parser)
carry the seed and the expected final state hash. make test replays each
log and byte-compares the hash. When the change is intended (sim_step,
action format, worldgen), bump the action log magic and re-record the
"# hash" lines in the same commit:
  for j in test/golden/*.log; do
    h=$(./pirr-cli --hash-only "$j")
    sed "s/^# hash .*/# hash $h/" "$j" > "$j.new" && mv "$j.new" "$j"
  done

Fuzz reports. fuzz_robustness and fuzz_credibility print
bit-deterministic JSON reports on stdout
(no transcendental libm in the metrics path); --ref byte-compares the
fresh report against the tracked one in fuzz/golden/ (rc=1 on any diff,
skipped when the oracle's "seeds" field != N). Per-axis semantics
(robustness/credibility, report versions) are in fuzz/README.

Sanitizer gate. CFLAGS_SAN on the command line, then
bmake clean clean-deps check; the command line reaches the rlk/pxl
sub-makes via MAKEFLAGS, so the whole tree is instrumented. The
CFLAGS_SAN block of config.mk.example instruments the pirr modules
only. Normal builds stay uninstrumented; golden hashes must not move
(sanitizers do not change FP semantics).

## Debugging a golden mismatch

Replay one golden (the log carries its seed):
  ./pirr-cli test/golden/x.log

To localize the first divergent action, compare old and new code:
  ./pirr-cli --json test/golden/x.log
The first checkpoint whose hash differs brackets the divergence in a
64-step window; bisect inside it with --steps K --hash-only under both
code states, then read the state at the first divergent step:
  ./pirr-cli dump K test/golden/x.log
A fuzz log is self-contained too:
  ./fuzz/fuzz_robustness log SEED [STEPS] > /tmp/a.log && ./pirr-cli /tmp/a.log

Report the expected hash, the obtained hash, the first divergent action
number and a log excerpt around that action.

## Devlog captures

`./pirr shots [STEP] LOG > shot.ppm` writes one P6 PPM frame
offscreen, with no display: the state after STEP actions, the whole log
(final state) by default. The output goes where the shell redirects it:
nothing in the repo is gitignored for it.
