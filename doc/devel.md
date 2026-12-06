# Development

## Commands

- make            build pirr + pirr-cli at the repo root
- make test       run the unit tests and replay the golden action logs
- make lint       shellcheck the scripts and lint the C code
- make fuzz       seed-sweep oracle gate over the tracked reports in
                  fuzz/golden/ (FUZZ_ROB_N=1000 FUZZ_CRED_N=64 by default;
                  override on the command line)
- make check      full gate: lint + test + fuzz, then the DEPS stamp
- make deps       re-stamp DEPS with the rlk/pxl commits
- make clean      remove the pirr objects; make clean-deps also cleans
                  rlk and pxl

## pirr-cli

Single-run CLI and log inspection (full flag list in src/cli/main.c):

    ./pirr-cli [--seed N] [--steps K] [--report-json out|-] [--hash-only]
               [--save f] [--load f] [log]     (no log = stdin)
    ./pirr-cli verify [log]           seek-vs-direct hash check
    ./pirr-cli dump K [log]           state at step K
    ./pirr-cli map K R [log]          ASCII map radius R at step K
    ./pirr-cli stop COND [log]        replay until COND holds (rc 1 if never)
    ./pirr-cli bisect COND [log]      first step where COND holds, O(log n)
    ./pirr-cli fork K IN OUT [ACT...] OUT = "-" writes the fork on stdout

COND: dead | hash != 0xH | tile = NAME | NEED < X (thirst/hunger/...)
--seed may be omitted when the log carries a "# seed N" line.
A "-" log positional reads stdin. Exit codes: 0 ok, 1 verify mismatch or
stop/bisect never, 2 usage, 3 action log, 4 save/load.

## Fuzz

fuzz/ owns the mass harness fuzz_pirr: sources, Makefile, AFL corpus and
the tracked oracle reports in fuzz/golden/. The command contract
(subcommands, report formats, exit codes) is in fuzz/README and the
usage() banner of fuzz/main.c.

- oracle gate: make fuzz (--ref byte-compare, rc=1 on any diff)
- smoke without the byte-compare:
      make -C fuzz fuzz FUZZ_ROB_N=100 FUZZ_CRED_N=16
- re-record after an intentional worldgen change:
      bmake -C fuzz record
  then review the diff and run make deps in the same commit
- one seed's policy log replays standalone:
      ./fuzz/fuzz_pirr log SEED > /tmp/j.log && ./pirr-cli /tmp/j.log
- crash repro under gdb: rebuild sanitized first (CFLAGS_SAN on the
  command line, so the rlk/pxl sub-makes are instrumented too via
  MAKEFLAGS), bmake clean clean-deps check, then:
      gdb -batch -ex run -ex bt --args ./fuzz/fuzz_pirr stdin < /tmp/j.log

## File formats

pirr reads and writes a few files. Each format is specified in one place
only; this list says where.

- Action log (text, magic "pirr-action-log v9", LF line endings): grammar
  and version history in src/core/action_log.h. Replayed by pirr-cli and
  pirr --log, produced by fuzz_pirr log, kept as golden replays in
  test/golden/.
- Save (binary, native-endian, same-machine only, not portable): "PSIM" v6
  sim section, then the rlk world section and a "PSUM" v1 chunk summary
  section. Contract in src/core/sim.h and src/core/world.h, used by
  pirr-cli --save/--load.
- Shots: P6 PPM images (standard format), written by pirr --shots-dir.
- Reports: JSON on stdout (standard format), written by pirr-cli
  --report-json (single run, "pirr-report v5") and by fuzz_pirr
  robustness/credibility (mass "pirr-fuzz-*" reports, byte-stable,
  tracked in fuzz/golden/).
- DEPS: provenance stamp of the rlk/pxl commits the tracked oracles were
  built against, refreshed by make deps.

## Oracles

Golden replays. Each test/golden/*.log is one self-contained case: a
"# seed N" and a "# hash H" header (comment lines, ignored by the parser)
carry the seed and the expected final state hash. make test replays each
log and byte-compares the hash. A changed hash means a mechanics change,
and it is never silent. When the change is intended (sim_apply, action
format, worldgen), bump the action log magic and re-record the "# hash"
lines in the same commit:
  for j in test/golden/*.log; do
    h=$(./pirr-cli --hash-only "$j")
    sed "s/^# hash .*/# hash $h/" "$j" > "$j.new" && mv "$j.new" "$j"
  done

Fuzz reports. fuzz_pirr prints bit-deterministic JSON reports on stdout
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

Pass --report-json - for the per-checkpoint hashes. Then bisect the
log: truncate it at step k (keep the magic line), replay, and compare
hashes; the first divergent checkpoint localizes the bad action.
A fuzz log is self-contained too:
  ./fuzz/fuzz_pirr log SEED [STEPS] > /tmp/j.log && ./pirr-cli /tmp/j.log

## Devlog captures

./pirr --seed N --log F --frames K --shots-dir /tmp/pirr-shots writes P6 PPM
frames offscreen, with no display. The shots dir is a scratch dir outside
the repo (ephemeral, regenerable): nothing in the repo is gitignored for it.
