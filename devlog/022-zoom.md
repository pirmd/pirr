---
entry: 022
date: 2026-11-27
title: keyboard zoom +/- (1..4) and --zoom at launch
---

# 022 - zoom

The view zooms with `+` / `-` (factor 1..4, default 2, clamped), and
`--zoom Z` starts the game zoomed (also honored in `--shots-dir` mode).
Zoom is a pure view factor: base tile stays 16 px, tiles are scaled with
`pxl_blit_transformed` (nearest neighbor, camera offset applies), the
sprite and marker scale as z x z blocks, and all text is scaled by
re-stamping each glyph as z x z blocks (outline included, empty pixels
skipped -- no black behind text). The player stays centered at any zoom
and the canvas is fully covered (one extra tile row/column each side,
clipped by the scissor). No sim time, no sim change.

Verified at the pixel level (seed 42, initial state): at zoom 2 the
sprite's cloth block is 96 px (8x12 cells x 4) vs 24 px at zoom 1, zero
black pixels on the frame, message line drawn scaled at the bottom.
`bmake test` rc=0 (new `test_render_zoom`: coverage + centering at
z=2/4, clamp at 4, scaled message line, identical consecutive 1x
frames), `bmake lint` rc=0, `bmake fuzz` rc=0 byte-identical.
`./pirr --zoom 5` is rejected (usage, exit 2).

![zoom 1 (left) vs zoom 2 (right) on the sprite, same frame](img/022-zoom-1-vs-2.png)

![zoom 2, full 960x720 frame](img/022-zoom2-full.png)
