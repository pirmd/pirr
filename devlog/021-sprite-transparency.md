---
entry: 021
date: 2026-11-27
title: alpha-aware sprite (no more black box on light ground)
---

# 021 - sprite transparency

`pxl_draw_tile` / `pxl_blit_rect` are raw memcpys: the sprite's transparent
cells (`.` in the 16x16 grid, left as 0 in the atlas) were stamped over the
ground, so the character wore a black box on light tiles.

The sprite is now drawn pixel by pixel from the atlas, skipping the zero
cells (`draw_sprite` in src/app/render.c). The atlas stays the single
source of the sprite; no change in tiles.c/pxl. A native alpha-aware
`pxl_blit_rect` is planned in pxl (`pxl_draw_tile` and
`pxl_blit_transformed` both go through it) -- when pxl ships it, pirr
drops the local helper and goes back to `pxl_draw_tile`. Needed for
future NPC sprites too.

Verified at the pixel level, same frame (seed 42, initial state) rendered
with the old and the new code: the sprite tile goes from 136 black pixels
(transparent border stamped over the ground) to 0 -- the corner cell shows
the sand underneath (194,168,114). `bmake test` rc=0 with a new assertion
in test_render_offscreen (transparent corner cell leaves the ground
visible), `bmake lint` rc=0, `bmake fuzz` rc=0 byte-identical.

![before (left, black box on sandy ground) vs after (right, ground shows through)](img/021-sprite-before-after.png)
