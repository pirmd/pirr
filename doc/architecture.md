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
- ./headless CLI: --seed N --journal file [--steps K] [--report-json out]
  [--hash-only]; journal format v2; golden replays in test/golden/.
- Strict flow: input -> actions -> sim_apply -> state -> rendering.
  Never the reverse.
- Determinism: final state = f(seed, action log); same seed + same log =
  same state hash (reference values live in test/golden/*.hash).
- Tests: unit tests in test/ via `make test` (including seam-coherence and
  spawn-plausibility invariants); replay oracle `make replay`.
