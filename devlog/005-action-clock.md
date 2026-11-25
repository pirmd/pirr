---
entry: 007
date: 2026-11-21
title: action clock in seconds, journal v4
---

# 007 - action clock in seconds, journal v4

The walk now has a price: every action costs time on a sim clock in
seconds, and the clock is visible. The game starts at J1 08:00 and the HUD
shows it top-left as `J1 08:00` (day, hour, minute). Costs: move 2 s,
wait 10 s, place 10 s; the sum of the applied action costs always equals
the clock advance, and headless checks that invariant on every replay.

## What changed in code

- `src/core/action.h/.c`: journal format bumps to v4 (magic
  `pirr-journal v4`); the journal lines are textually unchanged, only the
  semantics change (was: 1 action = 1 turn). New `pirr_action_cost()`
  returns the cost in seconds of an action kind (0 for NONE), with
  `PIRR_COST_MOVE_S` 2, `PIRR_COST_WAIT_S` 10, `PIRR_COST_PLACE_S` 10.
- `src/core/sim.h/.c`: `pirr_sim_t.turn` is now the action clock in
  seconds, starting at `PIRR_CLOCK_START_S` (8*3600, J1 08:00);
  `pirr_sim_apply` advances it by `pirr_action_cost(a.kind)` instead of
  +1. `PIRR_ACT_NONE` still does not advance it. Save format bumps to
  version 2 (the stored clock is in seconds now). The clock is folded
  into `pirr_sim_hash` as before. `pirr_world_sync` stamps
  `last_visit` on the new clock unchanged.
- `src/app/render.c`: the dev HUD top-left line shows the clock as
  `J<day> HH:MM` (plus seed and position) instead of a raw turn count.
- `src/headless/main.c`: new debug invariant `clock_cost_sum` (clock
  after the applied journal = clock before + sum of action costs),
  printed in the plain summary; checked by the robustness fuzz over 1000
  seeds.
- `test/fuzz-robustness.sh` / `test/fuzz-credibility.sh`: emit journal
  v4 headers.

## Tests and oracles

- `test/test_core_sim.c`: action costs, clock starts at J1 08:00, the
  sum-of-costs invariant is asserted after every action of the script,
  journal header v4 (v3 rejected).
- Golden replays `test/golden/walk-42.journal` and `mark-42.journal`:
  re-recorded at v4 with their new reference hashes (in each journal's
  own `# hash` line). The hash change is the mechanics change itself:
  the clock folded into `pirr_sim_hash` now holds seconds. Replay with
  `./headless test/golden/walk-42.journal`.
- `test/fuzz/robustness.json`: re-recorded; the only diff is the policy
  string (`journal v4`). 1000 seeds: 0 crashes, 0 unplayable, 0 invariant
  violations (entities_inside_window and clock_cost_sum).
- `test/fuzz/credibility.json`: byte-identical, no re-recording -- world
  metrics do not depend on the clock.
- `bmake check` green (lint + test + fuzz + deps stamp), plus the
  from-scratch sanitized gate (`CFLAGS_SAN='-fsanitize=address,undefined'`):
  1000-seed fuzz clean, no ASan/UBSan report.

![HUD clock after the walk-42 replay](img/005-action-clock.png)

Offscreen capture of the final state of `test/golden/walk-42.journal`
(seed 42, 21 actions: 19 moves + 2 waits = 58 s of clock on top of the
J1 08:00 start): top-left reads `J1 08:00`.
