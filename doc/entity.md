# Entity life

The entity knobs, in game terms: what drains the survivor, how a
wound runs, what the pack costs. Units and contracts live with the
defines (src/core/entity.h caps and tiers, src/core/entity.c drain
and wound rates, src/core/item.h templates and yields,
src/core/sim.c action-side restores and rolls);
update this file in the same commit as any change. A knob change is
a mechanics change: re-record the oracles with it (doc/devel.md,
"Oracles").

## Needs

Four reservoirs in [0,1], 1 = satisfied, drained by the action clock
and clamped. The display tiers P0..P3 (P0 >= 0.70, P1 >= 0.40,
P2 >= 0.15, P3 below) double as the sim's thresholds: sleep cuts at
P3, a move turns risky at fatigue P2, the drain cascade triggers at
P2.

- thirst: empties in ~2.5 days; dry air and motion drain it faster
  (x1.5 moving), rest halves it
- hunger: empties in ~10 days; x1.2 moving, halved at rest
- fatigue: ~2 days idle, ~8 h walking; ~8 h of sleep recovers it.
  A full pack adds up to +50% drain on a move. Warmth, hunger or
  thirst at P2 tires x1.5 (the cascade)
- wounds tax thirst (bleeding) and fatigue, worse when infected

## Warmth

Warmth is not drained: it relaxes toward an equilibrium with a 1 h
time constant. The equilibrium scales the felt temperature (air minus
6.5 deg C per km of altitude) over a 20 deg C span, plus the
vegetation cover of the tile (x0.15) and metabolic heat when moving
(+0.25). A sleep with BED_BRANCHES (2) branches in the pack lays
them as a bed for BED_COVER_BONUS (+0.30). No lower clamp: on a cold
night the equilibrium is negative, warmth sinks to 0 and the cold
kills.

## Wounds

A wound is a severity 0..PIRR_WOUND_SEV_MAX (3) riding a state:
fresh from a hit, cleaned at water, infected once the dirt festers.

- fresh -> infected: 10%/h; a fresh wound cannot heal
- infected: worsens 20%/h, +1 severity, mortal at the cap; it never
  heals on its own
- cleaned, resting: heals 50%/h, -1 severity, gone at 0
- hits: a risky move (fatigue P2 on wet or steep ground, steep =
  summed E/S altitude steps past ROUGH_SLOPE_M, 30 m) rolls
  WOUND_MOVE_PM (30), a cut without a stone in the pack rolls
  WOUND_CUT_PM (20). A hit reopens a non-infected wound

## Pack and forage

The pack holds up to PIRR_INV_CAP items within PIRR_CARRY_LIMIT_KG
(15 kg), all or nothing. Items: berries 0.2 kg (0.20 hunger when
eaten), branch 1.5 kg, stone 2.0 kg.

- drink: needs water on a 4-neighbour tile, restores 0.50 thirst
- take: berries on fertile (>= 0.45) grass or sand, 1-3; stones on
  rock, 1-2; a picked tile is flagged harvested and yields nothing
  again
- cut: branches on a forest tile, 1-2; the forest becomes grass

## Dying

A reservoir at 0 kills with its cause (cold, thirst, hunger,
exhaustion); an infected wound at the severity cap that worsens kills
with the wound. Once dead the clock keeps running, nothing else
moves.
