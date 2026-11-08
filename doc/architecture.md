# Architecture

- src/core/ is the library: deterministic C99 simulation, depends on rlk
  only; public API in src/core/pirr.h. No display, no input.
- ./headless: CLI over the library, replays an action journal
  (--seed N --journal file [--steps K] [--report-json out] [--hash-only]).
- ./pirr: the game. src/app/ adds the pxl window, input and rendering on
  top of core. Strict flow: input -> actions -> sim_apply -> state ->
  rendering, never the reverse.
- Determinism: state = f(seed, action log). Golden replays in
  test/golden/ must reproduce their reference hash.
- Tests: unit tests in test/ via `make test`, which also runs the golden
  replay oracle: every test/golden/*.journal is replayed with its
  sibling .seed and the final hash compared to the sibling .hash; a
  mismatch fails the build. `make replay SEED=.. JOURNAL=..` is only the
  manual inspection tool (full report); the oracle is `make test`.
- Tile values: each tile carries a closed vector of continuous values
  (altitude in m, humidity 0-1, temperature in degC, fertility 0-1,
  cover 0-1) in a caller-owned side grid; the rlk tile carries the
  classified type. Every value is a pure function of (seed, wx, wy): the
  same world tile has the same values in any map or chunk containing it.
