---
entry: 012
date: 2026-11-27
title: UI language unified to English
---

# 012 - UI language unified to English

Every player-visible string is now English, ASCII only. The need
keywords and messages, wound keywords and messages, and item labels
were already English; the death screen and the launch seed prompt were
French ("Tu es mort.", "Graine [1] :") and are now English ("You are
dead.", "Seed [1]:", cause labels cold/thirst/hunger/exhaustion/wound,
"[r] retry  [n] new seed  [esc] quit"). The headless CLI output was
already English and is unchanged.

Pure presentation change: no sim, action, journal or save change, so
the golden hashes and both fuzz oracles are untouched.

![death screen after a day-1 death of exhaustion, seed 1](img/010-ui-en.png)
