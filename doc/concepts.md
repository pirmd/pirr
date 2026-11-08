# Concepts

- Action journal: a text log of player actions, one per line
  (`move N|E|S|W`, `wait`), magic line `pirr-journal v1`. Together with the
  seed it fully determines the final state.
- State hash: deterministic fold of seed, action clock, entities,
  tiles and tile values (`pirr_sim_hash`). Same seed + same journal = same
  hash; a hash that changes is a mechanics change, never silent.
- Golden replay: a committed (seed, journal, hash) triple under
  test/golden/; `make replay` must reproduce the reference hash.
- Devlog entry: a dated, numbered note in devlog/ telling what the game can
  now do, with facts and screenshots. It is not a test: the non-regression
  oracle is `test/golden/` (see doc/devlog.md).
