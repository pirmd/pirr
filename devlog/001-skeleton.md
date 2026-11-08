---
entry: 001
date: 2026-11-08
title: skeleton
---

# 001 — skeleton

First checkpoint of the project: a deterministic skeleton is playable.

![first look](img/001-first-look.png)

## What the game can now do

- Move turn by turn on a 64x64 world (arrow keys, space = wait, escape =
  quit), rendered in a pxl window: 22-color palette, 16x16 terrain tiles
  with seeded variants, 16x16 character sprite, dev HUD (coordinates, seed,
  tile inspector).
- Reproduce exactly: same seed + same journal = same state hash, enforced
  by the golden replay `test/golden/walk-42` —
  `make replay SEED=42 JOURNAL=test/golden/walk-42.journal`, checked by
  `make test`.

## What changed

- `src/core/` — headless deterministic simulation (C99, rlk only):
  `action`, `world`, `sim`, public header `pirr.h`. Strict flow:
  actions -> `pirr_sim_apply` -> state; `pirr_sim_hash` folds seed, clock,
  entities, tiles and values.
- `src/headless/` — `./headless` CLI:
  `--seed N --journal file [--steps K] [--report-json out] [--hash-only]`.
- `src/app/` — the `./pirr` pxl app.
- rlk gained a generic entity API (`entity.h`, header-only POD) with
  `test_entity.c`; pirr is its first real consumer.
- Journal format v1 (`pirr-journal v1` magic) and the first golden replay
  `test/golden/walk-42.{seed,journal,hash}`.
- `make`, `make test`, `make lint` green; the golden replay reproduces its
  reference hash on repeated runs (determinism check).

## Stats

- 37 files, about 1800 lines added. Public API: 8 functions. Tests:
  10 functions, 40 asserts.
- World (seed 42, headless `--report-json`, 64x64): water 658 / sand 611 /
  grass 1834 / forest 986 / rock 7.

## Limits at this checkpoint

- The world is a fixed test grid of zones, not seed-generated terrain.
- Terrain tiles are brightness-shaded per pixel and HUD text is
  anti-aliased, so on-screen pixels can leave the 22 palette entries while
  never leaving their hues. The palette remains the single source of hue;
  verified by counting distinct colors in the image above (646, all
  hue-compatible with the palette).
