---
entry: 015
date: 2026-11-27
title: 8-direction movement (journal v8, diagonal moves cost 3 s, numpad keys)
---

# 015 - 8-direction movement (journal v8, diagonal moves cost 3 s, numpad keys)

Moves are no longer limited to the 4 cardinal directions: the journal
gains `move NE/NW/SE/SW` (magic `pirr-journal v8`), costing 3 s instead
of 2 s for an axis-aligned move -- the diagonal is longer, and a blocked
diagonal (target water) still costs its 3 s like any blocked action. The
sim needed no change: `pirr_sim_apply` already moved in generic (dx, dy);
only `pirr_action_cost` became a function of the whole action instead of
the kind alone, and the parser accepts the 4 new tokens.

In the app, the numpad moves diagonally: KP_7 = NW, KP_9 = NE, KP_1 = SW,
KP_3 = SE (arrows stay cardinal), and vim-style keys work too: hjkl for
the cardinal directions, yubn for the diagonals (y = NW, u = NE, b = SW,
n = SE).

Oracle impact: journal v8 in all 6 goldens, hashes unchanged (the golden
actions are unchanged). fuzz-credibility byte-identical (worldgen
untouched). fuzz-robustness re-recorded: policy line only (walk now picks
among 8 directions), 0 crashes / 0 unplayable / 0 invariant violations over
1000 seeds -- the clock_cost_sum invariant covers the new diagonal cost.

![after diagonal moves NE, NE, SE, E, SW on seed 42](img/015-8-directions.png)
