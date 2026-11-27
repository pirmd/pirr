---
entry: 014
date: 2026-11-27
title: real terrain beyond the loaded window (fullscreen), no band/stretch/seam
---

# 014 - real terrain beyond the loaded window (fullscreen), no band/stretch/seam

In fullscreen the screen can be wider than the loaded 96x96-tile window
(1536 px), and the window only slides when the player crosses a chunk
boundary -- so anything drawn from the window edge alone (black band, or
stretched edge tiles) changed size with every step and jumped at each
chunk seam. The render now evaluates tiles on demand beyond the window:
new read-only core accessors `pirr_world_tile_any()` (in-window read,
otherwise single-tile worldgen evaluation with the recorded diffs
applied) and `pirr_world_alt_any()` (vals inside, field probe outside,
so the hillshade is continuous across the window edge). The world is a
pure function of (seed, position, diffs), so the screen always shows real
terrain, scrolling smoothly, with no artifact at the window edge.
One extra tile column/row is still drawn on each side so odd window sizes
(W or H not a multiple of 16) are fully covered; the scissor clips it.

Oracle impact: none -- read-only accessors, no sim/worldgen/journal/save
change; `pirr_sim_hash` unchanged, both fuzz oracles byte-identical.
Tests: `test_world_tile_any_outside_window` (out-of-window eval matches
the window once slid onto the tile, diffs applied, alt consistent),
`test_render_covers_odd_canvas` (650x470, corners covered),
`test_render_covers_screen_larger_than_window` (2000x1600, window slid
around, corners covered, player centered).
