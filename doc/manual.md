# Manual

The player reference: launch the game, read the screen, act. The ? overlay
in-game shows the same keys; the rest is discovered by playing.

## Launch

    ./pirr [--seed N]

--seed sets the game seed (1 by default). The window opens at 960x720
and resizes freely: drag its border, or F11 for fullscreen; the view
follows the window.

## Screen

The camera stays centered on the character:

- a word above the sprite warns of the body: "thirsty", "hungry",
  "cold", "tired", "wounded", "infected" -- steady when the need runs
  low, blinking when critical
- under the sprite, a [f] hint names what the ground offers here
  (drink, cut, take)
- the message line, bottom left, tells what just happened and repeats
  while a need stays pressing
- the pack panel, top right (i), counts items and mass
- placed markers show as diamonds on the map
- no clock: time passes per action; the F2 dev HUD shows clock, seed,
  position and needs

On death the screen sums up the run: survived time, cause, seed.

## Keys

Keys follow QWERTY physical positions. One key = one action, and every
action costs time on the game clock: a move is 2 s, a diagonal 3 s. View
and panel toggles are free.

Movement and wait:

- arrows, hjkl, yubn: move one tile (yubn diagonally)
- numpad 7/9/1/3: diagonal move NW/NE/SW/SE
- space: wait (10 s)

Actions:

- p: place a marker on the current tile
- f: contextual -- drink at water, cut forest, take pickables
- e: eat the first edible item in the pack
- c: clean a wound at water
- r: rest 10 min (recovers fatigue)
- s: sleep up to 8 h (cut short at a critical need)

View:

- i: pack panel (counts, mass / 15 kg)
- +/- and numpad +/-: zoom the view (1..4)
- F2: dev HUD (clock, seed, position, needs)
- F11: fullscreen
- ?: help overlay
- escape: quit

On death:

- r: replay the same seed
- n: next seed, no prompt
- escape: quit
