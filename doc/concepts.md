# Concepts

The game's vocabulary, one definition per concept. Mechanics and API
contracts live in the src/core headers.

- Action log: a text file of player actions, one per line. With the
  seed, it fully determines the final state. A "# seed N" comment line may
  carry the seed, making the log self-contained for replay. This is a
  technical artifact (src/core/action_log.h), not a game object.
- Logbook: the in-world counterpart (phase 3+, see doc/pitch.md "Memory"):
  a physical notebook the character fills by hand; its sketches make the
  game's map. The word "journal" is reserved for this object in design
  docs, "action log" for the replay file, so the two never mix.
- State hash: the deterministic fold of seed, clock, entities, tiles and
  tile values (pirr_sim_hash). Same seed and same log give the same
  hash.
- Golden replay: one committed action log in test/golden/ whose "# seed" and
  "# hash" header comments carry the seed and the expected state hash. It
  is the cross-machine reproducibility check.

World state, save and the clock:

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
- Action clock: the simulation time in seconds (sim.turn). Only applied
  actions advance it, each by its cost (src/core/action.h); the app is
  turn-based, so one key press is one action and real play time scales
  with the number of actions. A day is 86400 s. See doc/architecture.md
  "Scales" for the full unit choices.
