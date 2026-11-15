# Architecture

Three modules, with a single direction of dependencies:

- src/core is the headless simulation. It depends on rlk only and runs
  with no display, no input and no wall clock. Its modules are action,
  world and sim; the API lives in the headers, and consumers include core
  only through the pirr.h umbrella.
- src/app is the glue between core and the screen: pxl, input, rendering.
  It builds the pirr binary.
- src/headless is a CLI over core: journal replay, report, save/load. It
  builds the headless binary.

The strict flow is input -> actions -> sim_apply -> state -> rendering.
Never the reverse. Build commands and the oracle workflow are in
doc/devel.md.

## World model

The world is infinite and chunked. Fine tiles and continuous values are
pure functions of (seed, wx, wy), so a tile carries the same values in any
chunk that contains it. The macro layer (rlk_world_field) answers queries
without generating fine tiles.

The sim keeps only a sliding window of 3x3 chunks around the player. The
window is regenerated when the player crosses a chunk boundary. Outside
it, the world exists only as macro fields.

A player modification is a trace: a diff keyed by world tile, re-applied
whenever the tile, its chunk or the window is regenerated. Only the rlk
tile fields change, so a saved world is a seed plus its diffs.

Each loaded chunk carries an aggregated summary (tile counts, field stats,
last visit). Summaries are the sole support for what happens off-window:
lazy consumers such as ecology, decay or persistence read them and never
regenerate full chunks. A chunk that was never loaded is summarized on
demand.

## Determinism

The final state is a pure function of the seed and the action log.
pirr_sim_hash folds the seed, the clock, the entities, the tiles and their
values into a single number. Reference hashes live in test/golden/, and a
hash that changes means a mechanics change: it is never silent.

Worldgen is IEEE-exact, with no transcendental libm and no FMA contraction,
so hashes reproduce on any conforming machine.
