---
entry: 009
date: 2026-11-27
title: forage actions (drink/take/cut/eat) and the pack
---

# 009 - forage actions (drink/take/cut/eat) and the pack

The world now gives something back. Four new actions, each with its own
time cost on the action clock: `drink` (60 s) next to a water tile,
`take` (10 s) picks up everything pickable on the current tile, `cut`
(240 s) fells a forest tile into grass and yields branches, `eat <index>`
(300 s) eats an edible item from the pack. In the app: `F` is the
contextual key (drink at water, cut in forest, take on pickables), `E`
eats the first edible item, `I` toggles the pack panel top right
(per-kind counts and mass over the 15 kg carry limit). A blocked action
still costs its time, so the sum of the action costs always equals the
clock. Carried mass tires the mover: a full pack makes each move drain
50% more fatigue.

What grows where is a pure function of the seed and the tile: fertile
grass or sand grows berries, rock holds stones, forest is cut down.
Picked tiles are marked harvested (a tile flag), felled tiles become
grass (a tile diff) -- both persist in saves and replays.

## What changed in code

- `src/core/action.h/.c`: journal v5 with `drink`, `take`, `cut`,
  `eat <index>`; `pirr_action_t` gains an `arg` field (the eat index).
  Costs stay a pure function of the kind (move 2 s, wait/place/take
  10 s, drink 60 s, cut 240 s, eat 300 s).
- `src/core/entity.h/.c`: `pirr_item_t` (kind, mass kg, nutrition) and a
  fixed-cap inventory in `pirr_entity_t` bounded by
  `PIRR_CARRY_LIMIT_KG`; `pirr_tile_yield` / `pirr_tile_fell` derive what
  a tile holds from its type, values and a per-tile hash;
  `pirr_tile_water_adjacent` finds a drinking spot;
  `pirr_needs_update` takes the carried load and tires the mover.
- `src/core/sim.c`: `pirr_sim_apply` handles the four actions (drink
  restores thirst +0.5 clamped, take/cut are all-or-nothing against the
  pack limit and pose their tile diffs, eat restores hunger by the item's
  nutrition and removes it). The inventory is folded into
  `pirr_sim_hash`; the save format bumps to v4 and stores it.
- `src/app/main.c` / `render.c`: keys F/E/I, pack panel on toggle.
- `src/headless/main.c`: the `needs_monotone` invariant becomes
  `needs_in_bounds` (needs stay in [0,1]; drink/eat legitimately raise
  thirst/hunger), grepped by fuzz-robustness.

## Tests and oracles

- `test/test_core_items.c` (new): item templates, deterministic tile
  yield, take (picks up, marks harvested, costs, hash changes), cut
  (forest -> grass in window and single-tile eval, yields branches),
  drink (restores only next to water, clamped at 1), eat (index, edible
  only, item removed), pack limit (all-or-nothing, full pack blocks a
  take), save/load roundtrip with a non-empty pack (save v4).
- `test/test_core_sim.c` / `test_core_entity.c`: parse and costs of the
  new actions, journal v5 header, load factor on fatigue.
- Golden: `walk-42` and `mark-42` re-recorded at journal v5, plus a new
  `test/golden/forage-42.journal` that drinks at the spawn shore, walks
  to a forest, cuts it, takes berries on fertile sand and eats one
  (hash `a9a07ab04ae37e9f`). Replay with
  `./headless test/golden/forage-42.journal`.
- `test/fuzz/credibility.json` byte-identical (worldgen untouched);
  `test/fuzz/robustness.json` re-recorded, the only diff is the policy
  line naming journal v5. 1000 seeds: 0 crashes, 0 unplayable,
  0 invariant violations.
- `bmake lint`, `bmake test`, `bmake fuzz` green, plus the from-scratch
  sanitized gate (`bmake clean clean-deps check` with
  `CFLAGS_SAN='-fsanitize=address,undefined -fno-sanitize-recover=all'`).

![After the forage replay on seed 42: the felled tile is grass now](img/007-forage.png)

Offscreen capture of seed 42 after `test/golden/forage-42.journal`:
the player stands on fertile sand south of the tile it felled (grass,
where forest stood), with one branch left in the pack after eating a
berry. Repro: `./pirr --seed 42 --journal test/golden/forage-42.journal
--frames 1 --shots-dir /tmp/shots`.
