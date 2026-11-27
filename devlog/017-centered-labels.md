---
entry: 017
date: 2026-11-27
title: window title "pirr", sprite-anchored labels centered on the sprite
---

# 017 - window title and centered sprite labels

Two small presentation fixes:

- **Window title** is now the fixed string `pirr` instead of the basename
  of argv[0] (`pxl_app_cfg_t.title`).
- **Labels anchored on the sprite are centered on it**: the need keywords
  above the sprite (`thirsty`, `hungry`, ... and `wounded`/`infected`) and
  the contextual `[f] drink|cut|take` hint below it. The old x was a fixed
  `W/2 - 24` (left-aligned guess); now it is `W/2 - pxl_str_bounds(s).w/2`,
  so it stays centered at any window size and for any word length.
  Pure render, no sim change.

Verified at the pixel level on seed 42 (journal of 16000 waits, keywords
appear from shot 9 up): keyword text spans x=[450..508] with center 479
against the sprite center 480 (the 0.5 px is the odd-width rounding), hint
`[f] drink` spans [441..518], center 479.5.

Oracle impact: none. `bmake test` rc=0, goldens replay with unchanged
hashes.

![zoom on the sprite: three need keywords stacked above it, "[f] drink" centered below](img/017-centered-labels.png)
