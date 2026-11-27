---
entry: 020
date: 2026-11-27
title: help overlay on ? (modal panel, categories, 2x mini font zoom)
---

# 020 - help overlay on ?

The `?` key (QWERTY slash position) toggles a transient help overlay: an
opaque dark panel (`PAL_OUTLINE`, pxl has no alpha and a solid panel is
the readable convention for a modal) centered on screen, with a 2 px
accent border, a centered accent title `~ keys ~`, then the keys grouped
by category -- accent header, blank line between groups, key lines in
HUD color:

- actions: move (arrows / hjkl / yubn / KP1-9, diagonals 3 s), wait
  space, marker p, act f = drink / cut / take, eat e, clean c, rest r,
  sleep s
- view: pack i, zoom +/-, fullscreen F11, dev HUD F2
- app: help ?, quit esc, on death r replay seed / n next seed

The panel text uses a mini font zoom: glyphs are stamped at 2x
(`draw_str_z`, same mechanism as the view zoom), reduced to 1x when the
window is too small for the 2x panel. Inspired by the pxl fontview demo
(centered modal, bordered panel). Pure view toggle, no sim time (same
pattern as the `i` pack toggle). Off by default, reset on each new life.
Pure render, no sim change.

Verified at the pixel level (seed 42, offscreen 960x720 frame with the
overlay on): panel 798x292 centered at (480, 360), ~230k panel pixels,
~13k HUD text pixels, ~6k accent pixels (border + title + category
headers); with the overlay off the central block is pixel-identical to
the frame before (`test_render_help_overlay` in test_app_render.c, which
also asserts the accent border/title).

Oracle impact: none. `bmake test` rc=0 (goldens unchanged),
`bmake lint` rc=0, `bmake fuzz` rc=0 byte-identical.

![zoom on the help panel](img/020-help-zoom.png)

![full 960x720 frame with the help overlay open](img/020-help-overlay.png)
