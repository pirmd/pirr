---
entry: 010
date: 2026-11-27
title: rest/sleep actions, branch bed, death by cold
---

# 010 - rest/sleep actions, branch bed, death by cold

Two new actions, each with its own time cost on the action clock: `rest`
(10 min, key `R`) recovers fatigue, and `sleep` (up to 8 h, key `S`)
recovers it fully over a night. While resting, the other needs drain at
half rate (basal metabolism); warmth keeps relaxing toward its
equilibrium, so resting in the cold cools you down - acting is what warms
you (metabolic heat), and the felt temperature now also drops with
altitude (lapse rate) on top of the tile cover.

A `sleep` is cut short when a need reaches the critical tier P3: you wake
up critical instead of dying in your sleep. The clock then advances by
less than the nominal 8 h - the only action that can cost less than its
declared time; every other action is atomic and a blocked action still
costs its full time.

The branch bed: a `sleep` with at least 2 branches in the pack lays them
as insulation (a condition on the action, not a recipe). On a cold tile
the bedded sleeper reaches P3 later - an open night costs, a prepared
night passes.

Death by cold: when warmth relaxes to 0 on a freezing tile, the entity
dies (dead flag, shown as "Tu es mort." in the app; the full death
screen with cause and survival time is the next milestone). After death
the clock keeps advancing but nothing else happens. Journal v6, save
format v5, goldens re-recorded (a new `sleep-42` golden locks the sleep
path); fuzz credibility byte-identical, robustness re-recorded (policy
line only - the fuzz walk now includes 2% rest and 1% sleep, zero
violations over 1000 seeds).

## What changed in code

- `src/core/action.h/.c`: journal v6, `rest` (600 s) and `sleep`
  (28800 s max) actions and costs.
- `src/core/entity.h/.c`: entities carry a `dead` flag;
  `pirr_needs_update` takes a `pirr_needs_ctx_t` (tile, active, resting,
  load, cover bonus); resting recovers fatigue and halves the drains;
  the warmth equilibrium is now the felt temperature (air minus the
  altitude lapse) plus cover (plus bed bonus) plus metabolic heat, with
  no lower clamp - a negative equilibrium is how the cold kills.
- `src/core/sim.c`: sleep duration is probed on a copy of the needs in
  60 s steps and cut at the first P3 need; the bed consumes 2 branches;
  warmth at 0 flags death; the dead flag is folded into the hash and
  stored (save v5).
- `src/headless/main.c`: the clock invariant now checks the effective
  advance per action (never more than the nominal cost; only `sleep` may
  advance less).
- tests: rest recovers fatigue, full sleep on a mild tile, sleep cut at
  P3, branch bed wakes later on a cold tile, scripted death by cold,
  dead flag through save/load; golden `sleep-42.journal`.

![sleep replay, seed 42](img/008-rest-cold.png)
