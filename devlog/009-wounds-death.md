---
entry: 011
date: 2026-11-27
title: wounds (dirty/infected), clean at water, death by any need, death screen
---

# 011 - wounds (dirty/infected), clean at water, death by any need, death screen

A wound is now a full state, not just a severity number: severity 0..3,
dirty until cleaned, infected once the dirt festers. A dirty wound turns
infected (deterministic roll, 10%/h), an infected wound worsens (20%/h)
and kills at severity 3, and a clean uninfected wound on a resting
entity heals (50%/h). Wounds come from two plausible sources: moving
while exhausted on wet or rough ground (3% per risky move), and felling
wood with no stone in the pack (2% per cut -- a stone is the tool). A
wound bleeds (thirst drains faster) and tires, worse when infected.

The new `clean` action (60 s, key `C`) cleans a dirty wound at a water
tile; blocked elsewhere or with no wound, it still costs its time like
every blocked action. Journal v7.

Death is now possible from every reservoir: thirst, hunger, exhaustion
and cold kill when the reservoir reaches 0, an infected severity-3 wound
kills when it worsens. The cause is recorded (dead_cause) and shown on
the death screen: survival time, cause, seed -- three lines, then `r`
replays the same seed, `n` prompts a new one, escape quits. Without
`--seed`, the seed is asked at launch. Save format v6 stores the wound
state and the death cause.

Two scripted scenarios lock the ends of a game: bouncing east/west
without ever resting dies of exhaustion on day 1 (seed 1, J1 16:00), and
drinking then sleeping eight nights survives past day 3 (seed 42,
golden `survive-42.journal`, alive at J4 00:08).

## What changed in code

- `src/core/entity.h/.c`: `pirr_wound_t` (severity/dirty/infected) on the
  entity, `pirr_death_cause_t` + `dead_cause`, `pirr_wound_update`
  (infection/aggravation/healing rolls hashed from seed+clock+id, no PRNG
  state), `pirr_wound_roll` takes a per-mille chance, `pirr_needs_update`
  takes the wound state (bleeding, worse when infected),
  `pirr_death_cause_name`.
- `src/core/action.h/.c`: journal v7, `clean` action (60 s).
- `src/core/sim.c`: `clean` at water, cut-without-stone wound roll, per
  entity wound progression and death checks (any reservoir at 0, infected
  severity-3 wound), dead_cause recorded; save v6; hash folds the wound
  state and the cause.
- `src/headless/main.c`: plain output gains `player dead` / `death cause`.
- `src/app`: `C` key, seed prompt at launch, death screen in render
  (survival time, cause, seed + replay keys), wound keyword on the same
  tier ramp as the needs ("wounded"/"infected", blinking at severity 3).
- tests: wound roll/progression/healing/mortality, bleed cascades, clean
  (at water / away / no wound), cut wound with and without a stone, death
  by thirst/hunger/exhaustion/wound/cold with cause, day-1 death scenario,
  3-days-survived scenario, save/load roundtrip with wound + cause,
  death screen pixels; goldens re-recorded at v7 plus `clean-42` and
  `survive-42`.

Oracle impact: fuzz credibility byte-identical (worldgen untouched);
robustness re-recorded (policy line only: +1% clean, journal v7, zero
crashes/violations over 1000 seeds). The golden hashes changed because
the wound state and dead_cause are now folded into pirr_sim_hash.

![death screen after a day-1 death of exhaustion, seed 1](img/009-wounds-death.png)
