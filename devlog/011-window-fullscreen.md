---
entry: 011
date: 2026-11-27
title: resizable window, fullscreen, real terrain beyond the window
---

# 011 - resizable window, fullscreen, real terrain beyond the window

The window is now 960x720 by default (60x45 tiles visible, was
640x480), overridable with `--width W --height H` (320..7680, invalid
value: usage on stderr, rc 2). F11 toggles fullscreen. The render no
longer assumes a fixed window: it reads the actual canvas size
(`cnv->pb`) at draw time, so camera, HUD, keywords, message line, pack
panel and death screen all follow any window size, including the
fullscreen switch (the backend buffer changes size on PXL_WM_RESIZE
and the next frame adapts).

Fullscreen ended the last fixed-frame assumption: the screen can be
wider than the loaded 96x96-tile window, and anything drawn from the
window edge alone (black band, or stretched edge tiles) changed size
with every step and jumped at each chunk seam. The render now
evaluates tiles on demand beyond the window through two new
read-only core accessors: `pirr_world_tile_any()` (in-window read,
otherwise single-tile worldgen evaluation with the recorded diffs
applied) and `pirr_world_alt_any()` (vals inside, field probe
outside, so the hillshade is continuous across the window edge). The
world is a pure function of (seed, position, diffs), so the screen
always shows real terrain, scrolling smoothly, with no artifact at
the window edge.

In both modes the tile field always covers the whole canvas: one
extra tile column/row is drawn on each side (clipped by the scissor),
so an odd resolution (W or H not a multiple of 16) leaves no black
band on an edge -- the camera still centers the player.

Pure app-layer change over read-only accessors: no sim, action,
journal or save change; `pirr_sim_hash` unchanged, golden hashes and
both fuzz oracles byte-identical. Tests:
`test_render_follows_canvas_size` (draws into a 640x480 buffer, the
player sprite at that buffer's center), `test_render_covers_odd_canvas`
(650x470, the four corners covered),
`test_render_covers_screen_larger_than_window` (2000x1600, window slid
around, corners covered, player centered) and
`test_world_tile_any_outside_window` (out-of-window eval matches the
window once slid onto the tile, diffs applied, alt consistent).

![spawn at the default 960x720, seed 42](img/011-window.png)
