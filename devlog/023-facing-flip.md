---
entry: 023
date: 2026-11-29
title: the character sprite mirrors when walking left
---

# 023 - facing flip

The player sprite now faces the direction of the last horizontal move:
walking left mirrors the sprite (the eyes shift to the left of the face),
walking right restores it. Vertical moves keep the current facing. The
facing is pure app state (`pirr_render_t.facing`, set from the move key in
`src/app/main.c`, both the interactive loop and the offscreen `--log`
replay): it never enters the sim, the state hash, saves or the action log,
so all golden replays and fuzz reports are byte-identical.

To make the flip visible the sprite's eye row is now asymmetric (one pixel
off-center, `src/app/sprite.h`); `draw_sprite` gained a `flip` parameter
that mirrors the source column in its pixel loop (`sx = 15 - px`), until
pxl ships the alpha-aware transformed blit and pirr drops its local sprite
blit. Other entities are not flipped yet (no per-entity facing; the loop
is the NPC-ready path).

Verified at the pixel level: `test_app_render` asserts the sprite grid
cell (5,8) is `PAL_EYE` with facing +1 and `PAL_SKIN` with facing -1 (and
back). Offscreen shots (seed 42, one `move E` vs one `move W`) show the
eye pixel at screen x 480 vs 474 mirrored. `bmake test` rc=0, `bmake lint`
rc=0, `bmake fuzz` rc=0 byte-identical; golden hashes unchanged.

![move E (left) vs move W (right), sprite crop x8, seed 42](img/023-facing-e-vs-w.png)
