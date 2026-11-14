#ifndef PIRR_SIM_H
#define PIRR_SIM_H

/* Simulation state: seed + world + entities + action clock.
 * Deterministic: final state = f(seed, action log). pirr_sim_apply is the
 * only mutator. No wall-clock time, no unseeded randomness. */

#include <stdint.h>

#include "rlk.h"

#include "action.h"
#include "world.h"

#define PIRR_MAX_ENTITIES 64
#define PIRR_PLAYER_ID    0   /* the player is entity 0, no special casing */

typedef struct {
    uint64_t  seed;
    uint64_t  turn;   /* action clock: every action costs exactly 1 turn */
    pirr_world_t      world;
    rlk_entity_t      ents_buf[PIRR_MAX_ENTITIES];
    rlk_entity_list_t ents;
} pirr_sim_t;

/* Init: infinite chunked world from seed, player spawned via
 * pirr_world_spawn (flat land near water), loaded window synced on the
 * spawn chunk. World buffers are caller-provided (see pirr_world_init). */
void pirr_sim_init(pirr_sim_t *sim, uint64_t seed,
                   rlk_tile_t *tile_buf, pirr_tile_vals_t *vals_buf,
                   pirr_chunk_rec_t *sum_buf);

/* Apply one action. MOVE, WAIT and PLACE advance the clock by 1 turn; a
 * MOVE into water or outside the loaded window is blocked (see
 * pirr_tile_enterable). PLACE poses a marker on the player's tile — a
 * persistent trace recorded by pirr_world_set. PIRR_ACT_NONE is a no-op:
 * returns 0, clock unchanged. Returns 1 if a move happened, 0 otherwise.
 */
int pirr_sim_apply(pirr_sim_t *sim, pirr_action_t a);

/* Deterministic state hash: folds seed, clock, entities, tiles and values. */
uint64_t pirr_sim_hash(const pirr_sim_t *sim);

/* Serialize the whole sim to f / load it back: a pirr section (magic,
 * version, seed, clock, entities) followed by pirr_world_save's sections
 * (world + traces + chunk summaries). pirr_sim_load expects sim already
 * initialized by pirr_sim_init with the same seed (the stored seed is
 * checked against sim->seed, else RLK_E_INVALID); it restores clock and
 * entities, loads the world, and re-syncs the window on the player.
 * A save/load roundtrip preserves pirr_sim_hash. Native-endian,
 * same-machine format. */
rlk_err_t pirr_sim_save(const pirr_sim_t *sim, FILE *f);
rlk_err_t pirr_sim_load(pirr_sim_t *sim, FILE *f);

#endif /* PIRR_SIM_H */
