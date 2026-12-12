# Architecture

Four modules, with a single direction of dependencies:

- src/core is the headless simulation. It depends on rlk only. It runs
  with no display, no input and no wall clock. Its modules are action,
  action_log, entity, world, metrics and sim. Consumers include core
  only through the pirr.h umbrella header.
- src/replay is the replay engine over an action log: step-by-step apply
  with serialized snapshots every 64 steps, so any step K is reachable as
  f(seed, log[0..K]) without a full replay, plus state inspection at a step
  (dump, map, conditions, debug shots). It depends on core only and needs
  the heap (snapshot tmpfiles), so it stays out of core. The invariant
  "the state at K never depends on the path taken" is checked by
  `pirr-cli verify` and test/test_replay.c. Pure log-text operations
  (fork) live in core's action_log.c instead.
- src/app is the glue between core and the screen: pxl, input, rendering.
  It builds the pirr binary.
- src/cli is a CLI over core and replay: action log replay, report,
  save/load, verify. It builds the pirr-cli binary.

The strict flow is input -> actions -> sim_step -> state -> rendering.
Never the reverse. Build commands and the oracle workflow are in
doc/devel.md.

## World model

The world is infinite and chunked. It has two layers.

Coarse layer: continuous fields (rlk_world_field), queried at any
coordinate without generating fine tiles. Outside the loaded window,
this is all that exists.

Fine layer: classified tiles in PIRR_CHUNK_SIZE-sized chunks. A fine tile has
two faces: the rlk tile (classified kind, flags) and the continuous
values of the parallel vals grid declared in world.h. Both are pure
functions of (seed, wx, wy), so a tile carries the same kind and values
in any chunk or window containing it.

The sim keeps a sliding window of 3x3 chunks around the player. It
regenerates the window when the player crosses a chunk boundary.

A player modification is a trace: a diff keyed by world tile, re-applied
whenever the tile, its chunk or the window is regenerated. Only the rlk
tile fields change. A saved world is a seed plus its diffs.

Each loaded chunk carries a record: an aggregated summary (tile counts,
field stats) plus a last-visit clock. Summaries are the sole support
for what happens off-window: lazy consumers such as ecology, decay or
persistence read them and never regenerate full chunks. A chunk that
was never loaded is summarized on demand.

The tuning knobs of the generator (noise fields, thresholds, climate,
spawn rules) are documented in doc/worldgen.md.

## Entities and needs

The sim holds a fixed-capacity list of entities (src/core/entity.h). The
player is entity 0; nothing special-cases it. A second entity drains its
needs the same way.

An entity is a position plus its own state:

- four continuous need reservoirs: thirst, hunger, warmth, fatigue, each
  in [0,1] with 1 = satisfied;
- a wound: a state machine (fresh from a hit, cleaned at water,
  infected once the dirt festers) over a severity 0..3;
- a dead flag with its cause;
- an inventory.

Every applied action ages all entities by its cost in seconds
(pirr_needs_update). Drains are modulated by the tile under the entity,
by the other needs and by the wound; warmth relaxes toward an
equilibrium. The full cascade is the contract in entity.h.

Wounds progress on their own clock (pirr_wound_update), on deterministic
rolls hashed from seed, clock and id; the progression contract is in
entity.h. A risky move under fatigue, or felling wood with no stone in
the pack, can wound the mover.

An entity dies when a reservoir reaches 0 (cold, thirst, hunger,
exhaustion) or an infected wound at the severity cap worsens. The cause is
recorded (dead_cause). After death the clock still advances but nothing
else happens. Needs, wounds, the dead flag and cause are folded into
pirr_sim_hash and stored in saves.

Needs are continuous reservoirs; the tiers P0..P3 (pirr_need_tier)
double as the sim's discrete thresholds (sleep cut at P3, risky move
at fatigue P2, drain cascade at P2) and drive the keywords and
messages of the app, never bars. The wound follows the same ramp on
its severity. The knobs and their game effect are documented in
doc/entity.md.

## Items and forage

An entity carries a fixed-cap inventory of items (berries, branches,
stones: kind, mass in kg, nutrition). The pack is bounded by a total mass
limit (PIRR_CARRY_LIMIT_KG). Carried mass tires the mover.

What grows on a tile is a pure function of the seed and the tile (kind
and values). Fertile grass or sand grows berries, rock holds stones, and
a forest tile is felled by `cut` into branches (a tile diff turning it to
grass). `take` picks up everything pickable on a tile and marks it
harvested (another flag diff). `drink` restores thirst next to water,
`eat <index>` eats an edible pack item, `clean` cleans a fresh wound
next to water.

These are action log lines with their own time cost (action_log.h, log
v9). A blocked action still costs its time, and the clock advance is
the sum of the action costs -- except a sleep, cut short when a need
reaches P3 ("Rest, sleep and cold").

## Rest, sleep and cold

`rest` (10 min) and `sleep` (up to 8 h) are log lines too. Resting
recovers fatigue and halves the other drains. Warmth relaxes toward an
equilibrium set by the felt temperature (air minus an altitude lapse),
sheltered by the tile cover and raised by metabolic heat when moving.

A `sleep` lays branches from the pack as an insulating bed. That is a
condition on the action, not a recipe. A sleep is cut short when a need
reaches tier P3, so its effective clock cost can be below the nominal
one. Every other action is atomic.

## Scales

Time, distance and mass each have one unit, chosen so the survival loop
reads in days, tiles and kilos:

- Time is the action clock in seconds (sim.h): one day is 86400 s, a game
  starts at J1 08:00, and every applied action advances the clock by its
  cost (action.h). The app is turn-based: one key press is one action,
  so play time grows with the number of actions, not with the wall
  clock. Three simulated days (259200 s) are nine sleeps (nine key
  presses) or 129600 moves.
- Distance is the tile. There is no meters-per-tile constant: meters exist
  only for altitude (PIRR_ALT_SCALE_M maps the altitude field to
  0..1200 m, sea level at 480 m, lapse 0.0065 C/m). The 2 s move cost is a
  game pace, not a physical speed, and the latitude temperature gradient
  (world.c, 512 tiles per 22 C) is a worldgen gradient, not a geographic
  scale. A chunk is 32 tiles, the loaded window 96x96 tiles, and the
  spawn guarantees water within a Chebyshev radius of 4 tiles.
- Needs are ratios against the clock: thirst empties in 2.5 days, hunger
  in 10 days, idle fatigue in 2 days, walking fatigue in 8 h. One drink
  restores 0.5 thirst, one berry 0.2 hunger: one 8 h sleep covers about a
  day of walking, one drink 1.25 days, one berry 2 days. These ratios, not
  the absolute seconds, are the design contract.
- Mass is in kg: berry 0.2, branch 1.5, stone 2.0. The pack holds 32 items
  and 15 kg, and the carried load adds up to 50% fatigue drain on moves.
- On screen a tile is 16 px times the zoom (1..4, default 2): the default
  960x720 window shows 30x22 tiles, camera centered on the player.

## Determinism

The final state is a pure function of the seed and the action log; the
fold is pirr_sim_hash (concepts.md, "State hash"). Reference hashes
live in test/golden/, replayed by make test; the never-silent rule for a
moved hash is in doc/devel.md, "Oracles".

Worldgen is IEEE-exact, with no transcendental libm and no FMA
contraction, so hashes reproduce on any conforming machine.
