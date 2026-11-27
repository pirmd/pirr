---
entry: 008
date: 2026-11-27
title: need tiers P0-P3, wounds, entity module
---

# 008 - need tiers P0-P3, wounds, entity module

The body now has a price. Every action ages the four needs (thirst, hunger,
warmth, fatigue) by its cost in seconds, and the needs show on screen as
tier keywords next to the player: nothing at P0, a message line at the
bottom on each tier entry, a persistent keyword from P2, and a blinking
keyword at P3 -- the only visual alert of the game. No bars anywhere. A
successful move under fatigue on wet or rough ground can also wound the
player (3% per risky move), and a wound bleeds, draining thirst faster.

## What changed in code

- `src/core/entity.h/.c` (new): `pirr_entity_t` = position + `pirr_needs_t`
  (four continuous reservoirs in [0,1], 1 = satisfied) + wound severity
  0..3. `pirr_needs_update` drains thirst/hunger/fatigue per second of
  action clock, modulated by the tile under the entity (temperature,
  humidity, cover) and by the other needs (cold, hunger or thirst tire
  faster); warmth relaxes toward a tile- and activity-dependent
  equilibrium. Reference drains on the compressed clock: thirst empties
  in ~2.5 days, hunger in ~10 days, fatigue in ~2 days idle / ~8 h
  walking. `pirr_need_tier` maps a value to P0..P3 (thresholds 0.70 /
  0.40 / 0.15). `pirr_move_risky` + `pirr_wound_roll`: deterministic wound
  roll from a hash of (seed, clock, id), no PRNG state.
- `src/core/sim.h/.c`: the sim stores `pirr_entity_t` (player = id 0, no
  special casing, a second entity drains the same way);
  `pirr_sim_apply` ages every entity by the action cost and can wound
  the player on a risky successful move. Needs and wounds are folded into
  `pirr_sim_hash`; the save format bumps to v3 and stores them. No
  journal change: no new action.
- `src/app/render.c`: keywords above the sprite from tier P2 up, blinking
  at P3; one message line at the bottom on tier entry; numeric needs on
  the dev HUD line.
- `src/headless/main.c`: new `needs_monotone` invariant in the plain
  summary (needs stay in [0,1], the draining ones never increase),
  grepped by fuzz-robustness over 1000 seeds.

## Tests and oracles

- `test/test_core_entity.c` (new): tier thresholds, monotone drain and
  tier transitions over 20000 waits (thirst reaches P3), a second debug
  entity draining too, wound roll determinism and cap at 3, the bleeding
  cascade, risky-move integration on a wet spawn, bounds in [0,1] over
  256 seeds x 256 mixed actions.
- `test/test_core_sim.c`: the save/load roundtrip now asserts needs and
  wound survive.
- Golden replays `test/golden/walk-42.journal` and
  `test/golden/mark-42.journal`: hashes re-recorded in each journal's own
  `# hash` line (`a0aa928a4eab31b3`, `48c590b0b1d43913`) -- the change is
  the needs/wounds folded into `pirr_sim_hash` itself. Replay with
  `./headless test/golden/walk-42.journal`.
- `test/fuzz/robustness.json` and `test/fuzz/credibility.json`:
  byte-identical, no re-recording (world metrics do not depend on entity
  state, and the credibility report drops the hash fields). 1000 seeds:
  0 crashes, 0 unplayable, 0 invariant violations (entities_inside_window,
  clock_cost_sum, needs_monotone).
- `bmake lint`, `bmake test`, `bmake fuzz` green, plus the from-scratch
  sanitized gate (`bmake clean clean-deps check` with
  `CFLAGS_SAN='-fsanitize=address,undefined -fno-sanitize-recover=all'`).

![Thirst and fatigue at P3 after a long idle stretch](img/006-needs-tiers.png)

Offscreen capture of seed 42 after 20000 `wait` actions (200000 s of
clock, J3 15:33): the dev HUD reads `thi 0.00 hun 0.77 wrn 1.00 fat 0.00
wnd 0`, the P3 keywords `tired` and `thirsty` show above the sprite
(blinking in game), and the message line reads `You can barely stand.`
Repro: `awk 'BEGIN{print "pirr-journal v4"; print "# seed 42";
for(i=0;i<20000;i++) print "wait"}' > /tmp/j && ./pirr --seed 42
--journal /tmp/j --frames 2 --shots-dir /tmp/shots`.
