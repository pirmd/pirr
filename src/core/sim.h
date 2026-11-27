#ifndef PIRR_SIM_H
#define PIRR_SIM_H

/* Simulation state: seed + world + entities + action clock.
 * Deterministic: final state = f(seed, action log). pirr_sim_apply is the
 * only mutator. No wall-clock time, no unseeded randomness. */

#include <stdint.h>

#include "rlk.h"

#include "action.h"
#include "entity.h"
#include "world.h"

#define PIRR_MAX_ENTITIES 64
#define PIRR_PLAYER_ID    0   /* the player is entity 0, no special casing */

/* Action clock in seconds: each applied action advances it by its cost
 * (pirr_action_cost), so the sum of the action costs equals
 * turn - PIRR_CLOCK_START_S -- except `sleep`, cut short at a P3 need, whose
 * effective advance can be smaller. */
#define PIRR_SEC_PER_DAY   86400u
#define PIRR_CLOCK_START_S (8u * 3600u)   /* J1 08:00 */

typedef struct {
    uint64_t  seed;
    uint64_t  turn;   /* action clock in seconds, starts at PIRR_CLOCK_START_S */
    pirr_world_t       world;
    pirr_entity_t      ents_buf[PIRR_MAX_ENTITIES];
    pirr_entity_list_t ents;
} pirr_sim_t;

/* Init: infinite chunked world from seed, player spawned via
 * pirr_world_spawn (flat land near water), loaded window synced on the
 * spawn chunk. World buffers are caller-provided (see pirr_world_init). */
void pirr_sim_init(pirr_sim_t *sim, uint64_t seed,
                   rlk_tile_t *tile_buf, pirr_tile_vals_t *vals_buf,
                   pirr_chunk_rec_t *sum_buf);

/* Apply one action: every action advances the clock by pirr_action_cost
 * (even a blocked one: drink without water, clean without a wound), except
 * SLEEP, cut short when a need reaches tier P3. A MOVE into water or
 * outside the loaded window is blocked (pirr_tile_enterable). PLACE poses
 * a marker trace on the player's tile; DRINK restores thirst if a
 * neighbour tile is water; TAKE picks up everything pickable on the
 * player's tile (and marks it harvested); CUT fells a forest tile to grass
 * and yields branches (and can wound when no stone is carried); EAT eats
 * inventory item a.arg if edible; CLEAN cleans a dirty wound if a
 * neighbour tile is water; REST/SLEEP only rest (a SLEEP lays branches
 * from the pack as an insulating bed). Every entity's needs then age by
 * the effective duration (pirr_needs_update, with the carried mass as
 * load) and its wound progresses (pirr_wound_update); a risky successful
 * MOVE can wound the player (pirr_move_risky, pirr_wound_roll). An entity
 * dies (dead flag + dead_cause) when a reservoir reaches 0 (cold, thirst,
 * hunger, exhaustion) or an infected severity-3 wound worsens. Once the
 * player is dead the clock still advances but nothing else happens.
 * PIRR_ACT_NONE is a no-op. Returns 1 if the player moved, else 0. */
int pirr_sim_apply(pirr_sim_t *sim, pirr_action_t a);

/* Deterministic state hash: folds seed, clock, entities (position, needs,
 * wound, dead flag and cause, inventory), tiles and values. */
uint64_t pirr_sim_hash(const pirr_sim_t *sim);

/* Serialize the whole sim to f / load it back: a pirr section (magic,
 * version, seed, clock, entities) then pirr_world_save's sections.
 * pirr_sim_load expects sim initialized by pirr_sim_init with the same
 * seed (checked, else RLK_E_INVALID), then restores clock, entities and
 * world, and re-syncs the window on the player. A roundtrip preserves
 * pirr_sim_hash. Native-endian, same-machine format. */
rlk_err_t pirr_sim_save(const pirr_sim_t *sim, FILE *f);
rlk_err_t pirr_sim_load(pirr_sim_t *sim, FILE *f);

#endif /* PIRR_SIM_H */
