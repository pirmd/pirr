# pirr manual

The player reference: launch the game, read the screen, act. The ? overlay
in-game shows the same keys; what things mean is in doc/concepts.md, and
the rest is discovered by playing.

## Launch

    ./pirr [--seed N] [--width W] [--height H]

--seed sets the game seed (1 by default). --width and --height set the
window size (960x720 by default).

## Keys

Keys follow QWERTY physical positions. One key = one action, and every
action costs time on the game clock: a move is 2 s, a diagonal 3 s. View
and panel toggles are free.

Movement and wait:

- arrows, hjkl, yubn: move one tile (yubn diagonally)
- numpad 7/9/1/3: diagonal move NW/NE/SW/SE
- space: wait

Actions:

- p: place a marker on the current tile
- f: contextual -- drink at water, cut forest, take pickables
- e: eat the first edible item in the pack
- c: clean a wound at water
- r: rest 10 min (recovers fatigue)
- s: sleep up to 8 h (cut short at a critical need)

View:

- i: pack panel (counts, mass / 15 kg)
- +/-: zoom the view (1..4)
- F2: dev HUD (clock, seed, position, needs)
- F11: fullscreen
- ?: help overlay
- escape: quit

On death:

- r: replay the same seed
- n: next seed, no prompt
