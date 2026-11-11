---
entry: 003
date: 2026-11-11
title: infinite chunked world, hillshaded rendering
---

# 003 — infinite chunked world, hillshaded rendering

Third checkpoint. The fixed 64x64 test map is gone: the world is now
infinite and chunked (rlk_world_t, 32-tile chunks), with a sliding 3x3
chunk window (96x96 tiles) loaded around the player and regenerated when
the player crosses a chunk boundary. Spawn is scanned on the macro layer
(first flat, enterable tile near water). Water blocks movement. Terrain is
hillshaded: the atlas carries 5 brightness levels per tile variant, and
the renderer picks the level per tile from the altitude gradient (NW
light) or, for water, from a depth ramp. Journal format bumped to v2 and
the golden replay regenerated — a justified mechanics
change (spawn, infinite world, water blocking); the reference lives in
`test/golden/walk-42.hash` and reproduces with
`make replay SEED=42 JOURNAL=test/golden/walk-42.journal`.

![chunked world](img/003-chunked-world.png)

## What the game can now do

- Walk in any direction without ever hitting a map edge; chunks generate
  on approach, seam-coherent by construction (each tile is a pure
  function of (seed, wx, wy), whatever chunk contains it).
- Spawn on flat land near water (seed 42: -125,-128, on sand at a lake
  shore) instead of the map centre.
- Read the relief without a legend: slopes are shaded (lit toward the
  SE), water darkens with depth, and water/sand/grass/forest/rock zones
  stay readable at a glance. The dev HUD shows absolute world coordinates
  (they can be negative now).

## What changed in code

- `src/core/world.c`: `pirr_world_t` embeds `rlk_world_t` (macro layer
  via `rlk_world_field` consultable without fine generation, diff list
  ready for persistence) plus the loaded window tilemap and its parallel
  vals grid. `pirr_world_sync` recentres/refills the window;
  `pirr_world_spawn` wraps `rlk_world_find` with the flat+near-water
  predicate. The zone writer bounds-guards the vals write, because
  single-tile probes (`rlk_world_tile`, spawn scan) evaluate tiles far
  outside the window.
- `src/core/sim.c`: MOVE is blocked by water or outside the window
  (clock still advances); spawn via `pirr_world_spawn`; the state hash
  folds the window origin, tiles and values — still a pure function of
  (seed, action log) since the window is a pure function of the player
  position.
- `src/app/`: atlas layout is now (type x variant) x shade level;
  `render.c` computes the shade level per tile from the continuous
  values. Colors always go through `pxl_argb` (raw pxl_t literals are
  endianness-dependent — the clear color was transparent blue before
  this fix).
- Journal v2 (grammar unchanged; bumped because sim semantics changed,
  per the repo's non-regression oracles); golden walk-42 regenerated.

## Stats

- 17 files, +507/-170. Public API: 11 functions (incl. 2 inline helpers).
  Tests: 17 functions, 61 asserts.
- World (headless `--report-json`, seed 42, loaded window 96x96 = 9216
  tiles): histogram water 1643 / sand 1178 / grass 4368 / forest 1990 /
  rock 37; Shannon entropy 1.843 bits, water fraction 0.178, land 0.822
  (entropy and fractions derived client-side from the histogram; spatial
  metrics still pending, see limits).
- Seam invariants tested, not assumed: every window tile equals the
  single-tile `rlk_world_tile` evaluation (also after far syncs at
  +/-1000s tiles), spawn plausible over 256 seeds (found, enterable,
  water within radius 4), long straight walk across chunk boundaries
  (seed 205, 300 steps west, window slides, no crash).

## Reading the image

`devlog/img/003-chunked-world.png`: 640x480 frame at the end of the
walk-42 journal — lake with shaded depth ramp bottom-right, sand shore,
plains and forest patches, rocky ridge bottom-left with lit/shadow
slopes, sprite on the shore, dev HUD with world coords (-125,-128 area)
and the tile values readout.

## Limits at this checkpoint

- World richness report still emits only the histogram over the loaded
  window; spatial metrics (entropy of pairs, patches, Moran, walkable
  components, LZSS ratio, per-field stats) are specified but not yet
  computed in core.
- No fuzz target yet (`make fuzz` over N seeds is still pending).
- Observation: with ~18% water the land is fragmented — a straight walk
  is often blocked within a few tiles (best 200/300 steps over 256 seeds
  x 4 directions); spawn always lands near water by construction.
