# Architecture

Three modules, with a single direction of dependencies:

- src/core is the headless simulation. It depends on rlk only. It runs
  with no display, no input and no wall clock. Its modules are action,
  entity, world, metrics and sim. Consumers include core only through the
  pirr.h umbrella header.
- src/app is the glue between core and the screen: pxl, input, rendering.
  It builds the pirr binary.
- src/headless is a CLI over core: action log replay, report, save/load. It
  builds the headless binary.

The strict flow is input -> actions -> sim_apply -> state -> rendering.
Never the reverse. Build commands and the oracle workflow are in
doc/devel.md.

## World model

The world is infinite and chunked. It has two layers.

Macro layer: continuous fields (rlk_world_field), queried at any
coordinate without generating fine tiles. Outside the loaded window,
this is all that exists.

Fine layer: classified tiles in PIRR_CHUNK-sized chunks. Each tile is a
pure function of (seed, wx, wy), so a tile carries the same type and
values in any chunk or window containing it.

Each fine tile has two faces: the rlk tile (classified type, flags) and
the continuous values of the parallel side grid declared in world.h.
Both are pure functions of (seed, wx, wy).

The sim keeps a sliding window of 3x3 chunks around the player. It
regenerates the window when the player crosses a chunk boundary.

A player modification is a trace: a diff keyed by world tile, re-applied
whenever the tile, its chunk or the window is regenerated. Only the rlk
tile fields change. A saved world is a seed plus its diffs.

Each loaded chunk carries an aggregated summary (tile counts, field
stats, last visit). Summaries are the sole support for what happens
off-window: lazy consumers such as ecology, decay or persistence read
them and never regenerate full chunks. A chunk that was never loaded is
summarized on demand.

## Entities and needs

The sim holds a fixed-capacity list of entities (src/core/entity.h). The
player is entity 0; nothing special-cases it. A second entity drains its
needs the same way.

An entity is a position plus its own state:

- four continuous need reservoirs: thirst, hunger, warmth, fatigue, each
  in [0,1] with 1 = satisfied;
- a wound: severity 0..3, dirty until cleaned at water, infected once the
  dirt festers;
- a dead flag with its cause;
- an inventory.

Every applied action ages all entities by its cost in seconds
(pirr_needs_update). Thirst, hunger and fatigue drain at rates modulated
by the tile under the entity (temperature, humidity, cover) and by the
other needs: cold, hunger or thirst tire faster, and a wound bleeds,
worse when infected. Warmth relaxes toward a tile- and
activity-dependent equilibrium.

Wounds progress on their own clock (pirr_wound_update). Dirty turns
infected, infected worsens and is mortal at severity 3, and a clean
wound on a resting entity heals. A successful move under fatigue on wet
or rough ground, or felling wood with no stone in the pack, can wound
the mover. The roll is deterministic, from seed, clock and id.

An entity dies when a reservoir reaches 0 (cold, thirst, hunger,
exhaustion) or an infected severity-3 wound worsens. The cause is
recorded (dead_cause). After death the clock still advances but nothing
else happens. Needs, wounds, the dead flag and cause are folded into
pirr_sim_hash and stored in saves.

Needs are continuous in the sim and discrete only at display. Tiers
P0..P3 (pirr_need_tier) drive the keywords and messages of the app,
never bars. The wound follows the same ramp on its severity.

## Items and forage

An entity carries a fixed-cap inventory of items (berries, branches,
stones: kind, mass in kg, nutrition). The pack is bounded by a total mass
limit (PIRR_CARRY_LIMIT_KG). Carried mass tires the mover.

What grows on a tile is a pure function of the seed and the tile (type
and values). Fertile grass or sand grows berries, rock holds stones, and
a forest tile is felled by `cut` into branches (a tile diff turning it to
grass). `take` picks up everything pickable on a tile and marks it
harvested (another flag diff). `drink` restores thirst next to water,
`eat <index>` eats an edible pack item, `clean` cleans a dirty wound next
to water.

These are action log lines with their own time cost (action_log.h, log
v9). Moves are cardinal (2 s) or diagonal `move NE/NW/SE/SW` (3 s). A
blocked action still costs its time, so the sum of the action costs
always equals the clock advance. The inventory is folded into
pirr_sim_hash and stored in saves.

## Rest, sleep and cold

`rest` (10 min) and `sleep` (up to 8 h) are log lines too. Resting
recovers fatigue and halves the other drains. Warmth relaxes toward an
equilibrium set by the felt temperature (air minus an altitude lapse),
sheltered by the tile cover and raised by metabolic heat when moving.

A `sleep` lays branches from the pack as an insulating bed. That is a
condition on the action, not a recipe. A sleep is cut short when a need
reaches tier P3, so its effective clock cost can be below the nominal
one. Every other action is atomic.

After death the app shows the death screen: survival time, cause, seed,
then replay the same seed (r) or take the next seed (n).

## Determinism

The final state is a pure function of the seed and the action log.
pirr_sim_hash folds the seed, the clock, the entities (position, needs,
wound, dead flag and cause, inventory), the tiles and their values into
a single number. Reference hashes live in test/golden/. A hash that
changes means a mechanics change, and it is never silent.

Worldgen is IEEE-exact, with no transcendental libm and no FMA
contraction, so hashes reproduce on any conforming machine.
