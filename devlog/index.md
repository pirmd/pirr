# Devlog index

The assembled view of devlog/: what each version shipped. Entries are
one file per notable player-visible change, committed with it and never
rewritten after the fact -- commands inside an entry describe the CLI
of its day; the living reference is doc/devel.md.

## Unreleased

Engine, test and fuzz work since v0.2.0 (replay and fuzz harnesses,
CLI lean-down, core renames) -- no player-visible change yet, so no
entry.

## v0.2.0 - 2026-12-05 - the survival loop and the app shell

The body has a price and the world gives something back: needs and
wounds, forage, rest and sleep, death with its cause and screen; the
3-day survival gate is passed (golden replay survive-42). The app grew
its shell: resizable window, fullscreen, outlined English UI, help,
zoom.

- 005 - the action clock in seconds
- 006 - need tiers P0-P3, wounds, entity module
- 007 - forage actions (drink/take/cut/eat) and the pack
- 008 - rest/sleep actions, branch bed, death by cold
- 009 - wounds (dirty/infected), clean at water, death screen
- 010 - UI language unified to English
- 011 - resizable window, fullscreen, real terrain beyond the window
- 012 - 8-direction movement
- 013 - contextual [f] hint and action-result messages
- 014 - outlined, centered text; dev HUD behind F2
- 015 - seed without prompt, message line that insists
- 016 - help overlay on ?
- 017 - sprite transparency
- 018 - zoom
- 019 - facing flip

## v0.1.0 - 2026-11-21 - phase 0: the infinite replayable world

A deterministic skeleton, playable and replayable: an infinite chunked
world, seed-driven tile values, a persistent marker, save and reload.

- 001 - skeleton
- 002 - seed-driven tile values
- 003 - infinite chunked world, hillshaded rendering
- 004 - place a marker, save and reload a game
