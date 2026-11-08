# Devlog

The devlog is the project's public, committed memory: one dated, numbered
entry per notable evolution of the game, telling what the game can now do
and what changed, with facts, figures and a few screenshots.

## Purpose

The devlog is not a test and guarantees nothing. The non-regression oracle
lives in `test/golden/`, enforced automatically by `make test` (each
`*.journal` is replayed with its sibling `.seed` and the final hash compared
to the sibling `.hash`). The devlog is the human-readable story on top of
that oracle: comparing two entries shows what a change did, in words and
pictures. When an entry cites a recipe (seed, journal, command), it is a
pointer to the golden replays, not a promise — the expected hash lives in
`test/golden/*.hash`, never in the entry.

## When to write an entry

After each notable change that visibly alters the game: new mechanic,
tileset/palette/sprite, worldgen, balance, milestone. Routine fixes and
refactors do not get entries. Manual trigger: the human invokes the devlog
skill; the agent drafts the entry, the human reviews and commits it. The
entry is committed alone, immediately after the commit it documents, so git
history itself provides the link (the documented commit is the parent of the
entry's own commit, `git rev-parse <entry-commit>^`). No hash is stored in
the entry, and nothing needs re-stamping after a rebase.

## Format

- `devlog/NNN-<slug>.md`, numbered and dated. Frontmatter stays minimal:
  `entry`, `date`, `title`.
- Body: first what the game can now do (player-visible), then what changed
  in code. Facts and figures only, never "it is fun"; fun is the human
  annotation.
- An optional, lightweight stats block when cheap to compute: the delta
  against the previous entry (`git diff --shortstat`), a few world numbers
  from the headless report. No mandatory per-zone line counts.
- 0-4 screenshots under `devlog/img/`, referenced from the body. They are
  illustrative captures of that moment. Once `make shots` exists they can be
  regenerated (`make shots SEED=.. JOURNAL=.. FRAMES=..`), but the devlog
  does not require pixel-perfect regeneration — that guarantee belongs to
  `test/golden/`.
- Recipes are cited as pointers, e.g.
  `make replay SEED=42 JOURNAL=test/golden/walk-42.journal`.

## Repository rules

- `devlog/` is tracked and committed (public), unlike the repo's private
  git-ignored notes. A tracked devlog file never references a git-ignored
  path, and never names private milestone labels.
- Edits under `devlog/` are autonomous, no approval needed. Agents never
  commit: the devlog role prepares the entry, the human commits it.
