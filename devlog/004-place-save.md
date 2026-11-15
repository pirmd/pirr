---
entry: 004
date: 2026-11-14
title: place a marker, save and reload a game
---

# 004 — place a marker, save and reload a game

The player can now leave a persistent trace in the world, and a game can be
saved and resumed. Journal format is now v3.

## What the game can now do

- `p` poses a marker (caillou) on the current tile, costs one turn. The
  marker is a persistent tile diff: it stays when the player walks away,
  when the loaded window slides, and after a save/load roundtrip.
- `headless --seed N --save out.bin` writes the whole state after the
  journal; `--load in.bin` restores it (the given seed must match the saved
  one, else exit code 4) and any journal is then applied on top, so a game
  can be resumed and continued.

![place a marker with `p`, then walk east: the accent diamond stays on the
spawn tile](img/004-place-marker.png)

Capture: seed 42, keys `p` then Right (HUD reads `turn 2 pos -124,-128`).
One-off Xvfb + ImageMagick shot of the game window, kept as a historical
capture; `make shots` produces new captures offscreen for future entries.

## What changed in code

- Action: new `place` journal line, format v3 (enum values now
  compiler-assigned); `pirr_sim_apply` routes it to `pirr_world_set` on the
  player's tile.
- Sim save/load: a sim section (magic, seed, clock, entities) followed by the
  world sections (rlk + chunk summaries); a roundtrip preserves
  `pirr_sim_hash`.
- Rendering: an outlined accent diamond on marked tiles (PAL_OUTLINE border
  so it reads on light ground, PAL_ACCENT fill on dark ground); key `p` in
  the game binary.
- Tests: +2 sim tests (place marks the tile in the window and in single-tile
  evaluation; save/load roundtrip preserves hash, turn and marker; wrong
  seed rejected). `make lint` rc=0, `make test` rc=0 (24 unit tests + golden
  replays), sdl backend builds and lints rc=0.

## Replays and fuzz

- `make replay SEED=42 JOURNAL=test/golden/walk-42.journal` — regenerated
  with the v3 magic, reference hash unchanged (move/wait semantics
  untouched); reference in `test/golden/walk-42.hash`.
- `make replay SEED=42 JOURNAL=test/golden/mark-42.journal` — new golden
  replay exercising `place` end to end; reference in
  `test/golden/mark-42.hash`.
- Fuzz rerun after the format bump (1000 seeds x 256 steps): crashes=0,
  unplayable=0, invariant_violations=0; the tracked report diff is the
  policy line only (journal v3).

## Stats

- Feature commit: 20 files changed, 350 insertions(+), 37 deletions(-).
- Window around the seed-42 spawn (96x96 tiles): water 1896, sand 1275,
  grass 4030, forest 1987, rock 28.
