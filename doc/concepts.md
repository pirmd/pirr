# Concepts

The game's vocabulary, one definition per concept. Mechanics and API
contracts live in the src/core headers.

- Action journal: a text log of player actions, one per line. With the
  seed, it fully determines the final state. A "# seed N" comment line may
  carry the seed, making the journal self-contained for replay.
- State hash: the deterministic fold of seed, clock, entities, tiles and
  tile values (pirr_sim_hash). Same seed and same journal give the same
  hash.
- Golden replay: one committed journal in test/golden/ whose "# seed" and
  "# hash" header comments carry the seed and the expected state hash. It
  is the cross-machine reproducibility check.
- Tile values: the closed per-tile vector of continuous values: altitude,
  humidity, temperature, fertility, cover. Each value is a pure function
  of (seed, wx, wy). Biome and surface type derive from these values, never
  from hand-painted rules.
- Trace: a recorded tile modification, re-applied on every regeneration and
  serialized with the seed. The player poses one with the place action.
- Save file: a serialized game: seed, clock, entities, and the world with
  its traces and summaries. A save/load roundtrip preserves the state hash.
- Chunk summary: an aggregated per-chunk record that lazy consumers read
  instead of re-evaluating every tile of a chunk.
