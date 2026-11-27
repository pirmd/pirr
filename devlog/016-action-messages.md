---
entry: 016
date: 2026-11-27
title: contextual [f] hint under the sprite, action-result messages on the message line
---

# 016 - contextual [f] hint and action-result messages

Two pieces of feedback that were specified but not implemented:

- **Contextual hint**: when the context offers something, `[f] drink` /
  `[f] cut` / `[f] take` is drawn under the sprite in the accent color
  (same precedence as the key: water adjacent > forest underfoot >
  pickable tile). Pure render -- the context now comes from a new read-only
  core query `pirr_context_action(sim, ent_id)` that the `f` key itself
  calls, so the hint can never disagree with the key.
- **Action-result messages**: `pirr_sim_apply` records its outcome in
  `last_result` and bumps `result_seq` (new transient fields, folded into
  neither the state hash nor the save -- journal v8, save v6 and all
  goldens unchanged). The render posts the message once per applied
  action, and it wins over a tier-transition message on the same frame.
  Moved / wait / placed stay silent (the world shows them); a blocked
  action that still costs its time says so: "No water nearby.",
  "Nothing to take here.", "Blocked.", ... Sober one-liners, no
  exclamation mark, per the spec.

Oracle impact: none. `bmake test` rc=0 (goldens replay with unchanged
hashes), `bmake fuzz` rc=0 byte-identical on both reports,
`bmake lint` rc=0. New tests: `test_action_results` in test_core_sim.c
(result codes per branch, context precedence, hash invariance of the
transient fields) and `test_render_action_message` in test_app_render.c
(message posted once, wait stays silent).

![seed 42 after a drink: "[f] drink" hint, "You drink." message](img/016-action-messages.png)
