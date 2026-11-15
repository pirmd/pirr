---
entry: 002
date: 2026-11-08
title: seed-driven tile values
---

# 002 - seed-driven tile values

Second checkpoint: per-tile continuous values (altitude, humidity,
temperature, fertility, cover) are now a pure function of (seed, wx, wy).

![tile values](img/002-tile-values.png)

Player-visible effect is small but real: the dev HUD's temperature readout
now follows absolute world latitude - the spawn-area tile reads 16.85 C at
the end of the walk, where the map-relative formula gave ~7 C at mid-map.
The world itself renders pixel-identical to entry 001; this is the first
worldgen change and the first golden-hash move since entry 001.

## What changed

- Tile values are pure functions of world position: the same world tile has
  the same values in any map or chunk containing it (the property chunked
  generation will rely on).
- Reproducibility is now tested, not assumed: purity test (interleaved
  seeds re-init bit-identical), documented value ranges, non-degenerate
  world. Cross-machine reproducibility rests on an IEEE-exact float
  pipeline (integer hashing, floorf/fabsf/fminf, +,-,*,/ only; no
  transcendental libm calls) compiled with -ffp-contract=off, no
  -ffast-math - the golden replay hash is the cross-machine oracle.
- Golden replay walk-42 moved (a justified mechanics change; the reference
  lives in `test/golden/walk-42.hash`):
  `make replay SEED=42 JOURNAL=test/golden/walk-42.journal`. Tile
  classification is unchanged (zones classify on altitude/humidity only),
  so tile-type counts are identical to entry 001. Action format unchanged,
  no journal-format bump.

## Stats

- 9 files, +122/-7. Public API: 8 functions. Tests: 12 functions,
  44 asserts.
- World (seed 42, headless `--report-json`, 64x64): water 658 / sand 611 /
  grass 1834 / forest 986 / rock 7 - unchanged from entry 001; only the
  temperature side value moved.

## Reading the image

Pixel diff against `devlog/img/001-first-look.png`: 558 differing pixels of
307200, all inside bbox x[202..415] y[14..20] - the dev HUD's second line.
The world renders pixel-identical; only the temperature readout moved. A
worldgen change that moves the hash without moving the pixels: the render
path stayed stable.

## Limits at this checkpoint

- Still a fixed test grid of zones, not seed-generated terrain at scale.
