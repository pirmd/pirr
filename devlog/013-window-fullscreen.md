---
entry: 013
date: 2026-11-27
title: resizable window (960x720 default, --width/--height) and F11 fullscreen
---

# 013 - resizable window (960x720 default, --width/--height) and F11 fullscreen

The window is now 960x720 by default (60x45 tiles visible, was 640x480),
overridable with `--width W --height H` (320..7680, invalid value: usage
on stderr, rc 2). F11 toggles fullscreen via `pxl_backend_toggle_fullscreen()`.

The render no longer assumes a fixed window: it reads the actual canvas
size (`cnv->pb`) at draw time, so camera, HUD, keywords, message line,
pack panel and death screen all follow any window size, including the
fullscreen switch (the backend buffer changes size on PXL_WM_RESIZE and
the next frame adapts). Offscreen `--shots-dir` captures keep the default
960x720. New unit test `test_render_follows_canvas_size` draws into a
640x480 buffer and checks the player sprite lands at that buffer's center.

The tile field always covers the whole canvas: one extra tile column/row
is drawn on each side (clipped by the scissor), so an odd fullscreen
resolution (W or H not a multiple of 16) leaves no black band on an edge
-- the camera still centers the player. Regression test
`test_render_covers_odd_canvas` draws into a 650x470 canvas and checks the
four corners are covered.

Pure app-layer change: no sim, action, journal or save change, so the
golden hashes and both fuzz oracles are untouched.

![spawn at the default 960x720, seed 42](img/013-window.png)
