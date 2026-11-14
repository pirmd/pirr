# Concepts

- Action journal: a text log of player actions, one per line
  (`move N|E|S|W`, `wait`, `place`), magic line `pirr-journal v3`. Together
  with the seed it fully determines the final state.
- State hash: deterministic fold of seed, action clock, entities,
  tiles and tile values (`pirr_sim_hash`). Same seed + same journal = same
  hash; a hash that changes is a mechanics change, never silent.
- Golden replay: a committed (seed, journal, hash) triple under
  test/golden/; `make replay` must reproduce the reference hash. Because
  core worldgen is IEEE-exact (no transcendental libm calls, no FMA
  contraction), the reference hash reproduces on any conforming machine:
  this is the cross-machine reproducibility check.
- Tile values: the closed per-tile vector of continuous values (altitude
  in m, humidity 0-1, temperature in degC, fertility 0-1, cover 0-1).
  Pure function of (seed, wx, wy), so a tile has the same values in any
  chunk containing it; biome and surface material are derived from these
  values, never painted by hand.
- Trace: a recorded tile modification (a diff keyed by world tile),
  re-applied whenever the tile, its chunk or the loaded window is
  (re)generated, and serialized with the seed by `pirr_world_save` /
  `pirr_world_load`. Only the rlk tile fields change; the continuous tile
  values stay a pure function of (seed, wx, wy). The player poses one with
  the `place` action (key `p`), which sets `PIRR_TILE_FLAG_MARKED` on the
  current tile.
- Save file: a serialized game (seed, clock, entities, then the world with
  its traces and chunk summaries) written/read by `pirr_sim_save` /
  `pirr_sim_load` (`headless --save` / `--load`). A save/load roundtrip
  preserves the state hash; the `--seed` given at load must match the
  saved seed.
- Chunk summary: per-chunk aggregated record (tile-type counts, continuous
  field stats, visit timestamp, future fields present but empty), computed
  at chunk generation and bit-identical to a recomputation from the pure
  world plus diffs; lazy consumers (ecology, degradation, traces) read it
  instead of re-evaluating every tile.
- Devlog entry: a dated, numbered note in devlog/ telling what the game can
  now do, with facts and screenshots. It is not a test: the non-regression
  oracle is `test/golden/` (see doc/devlog.md).
