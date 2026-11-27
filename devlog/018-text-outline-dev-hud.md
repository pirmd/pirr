---
entry: 018
date: 2026-11-27
title: outlined text over the map, dev HUD (clock included) behind F2
---

# 018 - text outline + dev HUD behind F2

Two readability fixes, pure render (no sim change, all oracles unchanged):

- **Glyph outline instead of a backdrop**: every text drawn over the map
  (need keywords, wound keyword, `[f]` hint, message line, pack panel, dev
  HUD, death screen) now goes through `draw_str_outline()` -- the string
  drawn 4x shifted by 1 px in `PAL_OUTLINE`, then once in its color. No
  black backdrop: the map stays bare, in windowed and fullscreen mode
  alike (decision of 2026-11-27, measured contrast HUD-on-sand 1.60:1 ->
  HUD-with-outline 10.81:1, terrain-independent). pxl has no alpha and no
  text outline, so the helper stays local to src/app; a pxl-native version
  (alpha fill_rect, outlined text, alpha-aware blit) belongs to the
  inter-version BILAN if a second consumer appears.
- **Dev HUD behind F2, clock included**: no HUD text is drawn by default.
  F2 shows the dev HUD (clock `J<day> HH:MM`, seed, position, tile values,
  numeric needs) and F2 again hides it -- the clock is not a special case.
  The player-facing time comes later from an in-world means (a watch found
  or crafted) or from the light of day/night (phase 2), not from a
  permanent overlay. F11 fullscreen and F2 dev HUD are both pure view
  toggles, no sim time.

Verified at the pixel level (seed 42, 16000-wait journal, keywords from
shot 9 up): with the HUD off the top-left block is pure terrain; toggling F2
adds the HUD-colored lines, toggling back restores the exact same pixels.
The `[f] drink` hint and the stacked need keywords carry their dark edge
and stay centered on the sprite (text center 479 vs sprite center 480).

Oracle impact: none. `bmake test` rc=0 (goldens unchanged, new
`test_render_dev_hud_toggle_and_outline` in test_app_render.c),
`bmake lint` rc=0, `bmake fuzz` rc=0 byte-identical.

![zoom on the sprite: outlined need keywords above, outlined "[f] drink" below](img/018-outline-sprite-zoom.png)

![full 960x720 frame, dev HUD hidden -- no text top-left](img/018-outline-full.png)
