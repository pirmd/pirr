# Architecture

- C99, two binaries at the repo root: `pirr` (game) and `headless`
  (headless simulation CLI).
- src/core/: pure deterministic simulation, depends on rlk only (modules:
  action, world, sim; public umbrella header pirr.h); compiles and runs
  with neither display nor input.
- src/app/: pxl + input + rendering glue (palette, tiles, sprite, render);
  depends on core and pxl, never the reverse. App modules include core
  only through the pirr.h umbrella.
- World: infinite and chunked (rlk_world_t, chunk = 32 tiles). Fine tiles
  and continuous values are pure functions of (seed, wx, wy); the macro
  layer (rlk_world_field) is consultable without generating fine tiles.
  The sim keeps a sliding window of 3x3 chunks (96x96 tiles) loaded around
  the player, regenerated when the player crosses a chunk boundary.
  Spawn: first flat enterable tile near water, scanned on the macro layer
  (rlk_world_find). Water blocks movement.
- Traces: a tile modification is recorded as a diff keyed by world tile
  (`pirr_world_set`) and re-applied on every (re)generation of the tile,
  its chunk or the loaded window; `pirr_world_save` / `pirr_world_load`
  serialize (seed + chunk + diffs), so a saved world reloads its traces.
  Only the rlk tile fields are modified — continuous values stay a pure
  function of (seed, wx, wy). The `place` action poses a marker on the
  player's tile (`PIRR_TILE_FLAG_MARKED`) through `pirr_world_set`.
- Sim save/load: `pirr_sim_save` / `pirr_sim_load` serialize a pirr section
  (magic, seed, clock, entities) followed by the world sections, so a whole
  game reloads; a save/load roundtrip preserves the state hash. Exposed by
  `headless --load` / `--save`.
- Chunk summary: at every window (re)generation, each of the 9 loaded
  chunks gets an aggregated summary (per-type tile counts, altitude and
  humidity min/max/mean, future flags/poi fields present and zero,
  last-visit turn) computed from the pure world plus diffs, stored in a
  bounded caller-provided table (PIRR_SUM_CAP) and serialized by
  `pirr_world_save` / `pirr_world_load` (a pirr section after the rlk
  one). `pirr_world_summary` inspects any chunk — computed on demand,
  not stored, if never loaded. Not folded into the state hash.
  `pirr_world_metrics` computes descriptive metrics over the loaded
  window on demand (headless report, tests; scratch caller-owned).
- ./pirr CLI: interactive window by default; with `--shots-dir D` it replays
  `--journal F` offscreen (no display, canvas over a plain buffer) and
  writes `--frames K` evenly spaced P6 PPM frames (shot-0000.ppm...) into D
  via `make shots SEED=.. JOURNAL=.. [FRAMES=..] [SHOTS_DIR=..]`.
- ./headless CLI: --seed N [--steps K] [--report-json out|-] [--hash-only]
  [--load in.bin] [--save out.bin] [journal] (no journal = stdin); journal
  format v3; golden replays in test/golden/. --report-json emits a
  "pirr-report v2" JSON ("-" = stdout): hash, checkpoints, invariants, and
  the window metrics of pirr_world_metrics (tile fractions, entropy /
  edge_frac / pair_entropy / patches / LZSS ratio over the type stream,
  per-field min/max/mean/Moran, walkable components). Metrics are computed
  only when a report is requested, so the fuzz path is unaffected.
- Strict flow: input -> actions -> sim_apply -> state -> rendering.
  Never the reverse.
- Determinism: final state = f(seed, action log); same seed + same log =
  same state hash (reference values live in test/golden/*.hash).
- Non-regression oracles, all rc-based and driven by make targets:
  - `make test` (quick local loop): unit tests (seam coherence, spawn
    plausibility) + golden replays — test/golden/*.hash must reproduce
    exactly; a changed hash means a mechanics change, never silent.
  - `make replay SEED=.. JOURNAL=..`: manual inspection of one replay.
  - `make fuzz` (script `test/fuzz.sh`): crash gate (rc=1 blocks) plus a
    tracked baseline report test/fuzz/report.json. Automatic part: rerun
    and compare (`sh test/fuzz.sh 1000 | cmp - test/fuzz/report.json`)
    fails if the committed report is stale. The content diff itself is a
    snapshot review done at commit time (worldgen changes must attach it).
  - `make worldcheck` (script `test/worldcheck.sh`): credibility check of
    the generated worlds — one headless report per seed at init state,
    seeds 1..64, in the tracked test/worldcheck/report.json. Its git diff
    at commit time reviews worldgen drift on the credibility axis
    (fractions, entropy, Moran, walkable connectivity), which the fuzz
    report does not cover.
  - `make check` (script `check.sh`, slow): full gate for CI/pre-commit —
    lint (C modules + shellcheck on the scripts) + tests on both pxl
    backends + fuzz + worldcheck, then `deps.sh` refreshes the stamp below.
  - `DEPS` (tracked; written by `deps.sh`, refreshed by `make check` after
    fuzz + worldcheck): the rlk/pxl commits the oracle reports were
    generated against, so a golden/report hash is always attributable to
    exact dependency versions; a `dirty` flag means the dependency tree
    had uncommitted changes when the reports were generated.
- Naming: `stats` = raw rlk kernels (rlk_stats_*), `metrics` = assembled
  quality measures (pirr_world_metrics, "metrics" section of the report),
  `worldcheck` = the world-credibility tool. One tool = one name shared by
  its script and its make target (test/worldcheck.sh ↔ make worldcheck,
  test/fuzz.sh ↔ make fuzz, check.sh ↔ make check).
