---
entry: 014
date: 2026-11-27
title: outlined, centered text over the map; dev HUD behind F2
---

# 014 - outlined, centered text; dev HUD behind F2

Text over the map moved from fixed guesses to readable conventions,
pure render (no sim change, all oracles unchanged):

- **Window title** is the fixed string `pirr` instead of the basename
  of argv[0] (`pxl_app_cfg_t.title`).
- **Sprite-anchored labels are centered on the sprite**: the need
  keywords above it (`thirsty`, `hungry`, ... and `wounded`/`infected`)
  and the contextual `[f] drink|cut|take` hint below use
  `W/2 - pxl_str_bounds(s).w/2`, so they stay centered at any window
  size and word length (the old x was a fixed `W/2 - 24`).
- **Glyph outline instead of a backdrop**: every text drawn over the
  map (need keywords, wound keyword, `[f]` hint, message line, pack
  panel, dev HUD, death screen) goes through `draw_str_outline()` --
  the string drawn 4x shifted by 1 px in `PAL_OUTLINE`, then once in
  its color. No black backdrop: the map stays bare, in windowed and
  fullscreen mode alike (measured contrast HUD-on-sand 1.60:1 ->
  HUD-with-outline 10.81:1, terrain-independent). pxl has no alpha and
  no text outline, so the helper stays local to src/app; a pxl-native
  version belongs to the inter-version bilan if a second consumer
  appears.
- **Dev HUD behind F2, clock included**: no HUD text is drawn by
  default. F2 shows the dev HUD (clock `J<day> HH:MM`, seed, position,
  tile values, numeric needs) and hides it again -- the clock is not a
  special case. The player-facing time comes later from an in-world
  means (a watch found or crafted) or from the light of day/night
  (phase 2), not from a permanent overlay.

Verified at the pixel level (seed 42, 16000-wait journal, keywords
appear from shot 9 up): keyword text spans x=[450..508] with center
479 against the sprite center 480 (the 0.5 px is the odd-width
rounding), hint `[f] drink` spans [441..518], center 479.5; with the
HUD off the top-left block is pure terrain, toggling F2 adds the
HUD-colored lines, toggling back restores the exact same pixels.

Oracle impact: none. `bmake test` rc=0 (goldens unchanged, new
`test_render_dev_hud_toggle_and_outline` in test_app_render.c),
`bmake lint` rc=0, `bmake fuzz` rc=0 byte-identical.

![zoom on the sprite: three need keywords stacked above it, "[f] drink" centered below](img/014-centered-labels.png)

![zoom on the sprite: outlined need keywords above, outlined "[f] drink" below](img/014-outline-sprite-zoom.png)

![full 960x720 frame, dev HUD hidden -- no text top-left](img/014-outline-full.png)
