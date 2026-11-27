---
entry: 019
date: 2026-11-27
title: no seed prompt (default 1, n = next seed), message line repeats at P2/P3
---

# 019 - seed without prompt + message line that insists

Two UX flow fixes:

- **No terminal seed prompt**: without `--seed` the game starts directly on
  seed 1 (same default as headless); after death, `n` starts the next seed
  (`seed + 1`) without prompting. The seed stays visible on the death
  screen, so any run remains replayable via `--seed`. The interactive
  launch no longer blocks on stdin. (Open variant, deliberately not taken
  yet: random default seed for a different world at every launch.)
- **The message line insists at P2/P3**: a tier transition still posts its
  message once on entry, and while a need or the wound stays at tier 2 or
  3 the top alert is re-posted every 120 frames (~2 s at 60 fps). An
  action-result message on the same frame still wins. Pure render, driven
  by the current sim state -- no sim change.

Oracle impact: none (app render + launch flow only). `bmake test` rc=0
(goldens unchanged, new `test_render_message_repeat` in
test_app_render.c: entry post, no re-post on an arbitrary frame, re-post
at the interval, action result wins on the repeat frame), `bmake lint`
rc=0, `bmake fuzz` rc=0 byte-identical.

![zoom on the message line at the bottom: "You are parched." re-posted while thirsty P3](img/019-msg-line-zoom.png)

(The sprite with its blinking P3 keyword and outlined `[f]` hint looks like
in entry 018: `img/018-outline-sprite-zoom.png`.)
