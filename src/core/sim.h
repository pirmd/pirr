#ifndef PIRR_SIM_H
#define PIRR_SIM_H

/* Simulation state: seed + world + entities + action clock.
 * Deterministic: final state = f(seed, action log). pirr_sim_step is
 * the only mutator during play; pirr_sim_load restores a state produced
 * the same way. No wall-clock time, no unseeded randomness. */

#include <stdint.h>

#include "rlk.h"

#include "action.h"
#include "entity.h"
#include "world.h"

#define PIRR_MAX_ENTITIES 64
#define PIRR_PLAYER_ID    0   /* the player is entity 0, no special casing */

/* Action clock in seconds: each step advances it by its action cost
 * (pirr_action_cost), so the sum of the action costs equals
 * turn - PIRR_CLOCK_START_S -- except `sleep`, cut short at a P3 need, whose
 * effective advance can be smaller. */
#define PIRR_SEC_PER_DAY   86400u
#define PIRR_CLOCK_START_S (8u * 3600u)   /* J1 08:00 */

/* pirr_result_t is the outcome of the last applied action, for UI
 * feedback (the message line). Transient: pirr_sim_hash and pirr_sim_save
 * fold/write their fields explicitly, so these two never affect the state
 * hash, the save format or the action log. */
typedef enum {
    PIRR_RES_NONE = 0,   /* PIRR_ACT_NONE, or stepped while dead */
    PIRR_RES_MOVED,
    PIRR_RES_MOVE_BLOCKED,
    PIRR_RES_WAIT,
    PIRR_RES_PLACED,
    PIRR_RES_DRUNK,
    PIRR_RES_DRINK_BLOCKED,
    PIRR_RES_TOOK,
    PIRR_RES_TAKE_BLOCKED,
    PIRR_RES_CUT,
    PIRR_RES_CUT_BLOCKED,
    PIRR_RES_ATE,
    PIRR_RES_EAT_BLOCKED,
    PIRR_RES_RESTED,
    PIRR_RES_SLEPT,
    PIRR_RES_CLEANED,
    PIRR_RES_CLEAN_BLOCKED,
} pirr_result_t;

typedef struct {
    uint64_t  seed;
    uint64_t  turn;   /* action clock in seconds */
    pirr_world_t       world;
    pirr_entity_t      ents_buf[PIRR_MAX_ENTITIES];
    pirr_entity_list_t ents;   /* points into ents_buf (pirr_sim_init) */
    pirr_result_t last_result;  /* of the last pirr_sim_step */
    uint32_t  result_seq;   /* bumped on each step; lets the UI post once */
} pirr_sim_t;

/* pirr_sim_init builds the sim: infinite chunked world from seed, player
 * spawned via pirr_world_spawn (flat land near water), loaded window
 * synced on the spawn chunk. buf is caller-provided and borrowed (see
 * pirr_world_init). */
void pirr_sim_init(pirr_sim_t *sim, uint64_t seed, pirr_world_buffers_t *buf);

/* pirr_sim_step steps the sim by one action: state_n = step(state_n-1,
 * action_n). The clock advances by pirr_action_cost (blocked actions cost
 * their time too, SLEEP is cut short at tier P3, PIRR_ACT_NONE is a
 * no-op); applied actions age all entities and can kill them. Returns 1
 * if the player moved, else 0. */
int pirr_sim_step(pirr_sim_t *sim, pirr_action_t a);

/* pirr_context_action returns the action the contextual key would
 * produce for entity ent_id standing here -- DRINK if a neighbour tile is
 * water, else CUT on a forest tile, else TAKE if the tile yields
 * pickables, else NONE. Same precedence as the interactive key. */
pirr_action_t pirr_context_action(const pirr_sim_t *sim, int ent_id);

/* pirr_sim_hash returns the deterministic state hash: folds seed, clock,
 * entities (position, needs, wound, dead flag and cause, inventory),
 * tiles and values. */
uint64_t pirr_sim_hash(const pirr_sim_t *sim);

/* pirr_sim_save serializes the whole sim to f; pirr_sim_load loads it
 * back after pirr_sim_init with the same seed (checked, else
 * RLK_E_INVALID): a pirr section, then pirr_world_save's sections. A
 * roundtrip preserves pirr_sim_hash. Little-endian (rlk serialize.h). */
rlk_err_t pirr_sim_save(const pirr_sim_t *sim, FILE *f);
rlk_err_t pirr_sim_load(pirr_sim_t *sim, FILE *f);

/* pirr_sim_entities_inside_window / pirr_sim_needs_in_bounds: debug
 * invariants over the sim state, checked per step by the binaries and the
 * fuzz harness -- every entity stands on a tile inside the loaded window,
 * and every need stays in [0,1] (needs may rise: drink/eat restore
 * thirst/hunger). */
int pirr_sim_entities_inside_window(const pirr_sim_t *sim);
int pirr_sim_needs_in_bounds(const pirr_sim_t *sim);

/* pirr_sim_step_check_t: per-step debug invariants over one applied
 * action. */
typedef struct {
    int cost_ok;       /* advance <= action cost (SLEEP may fall short) */
    int entities_ok;   /* pirr_sim_entities_inside_window */
    int needs_ok;      /* pirr_sim_needs_in_bounds */
    int needs_mono_ok; /* needs only decrease, except warmth relaxes toward its
                          equilibrium and DRINK/EAT/REST/SLEEP restore theirs */
} pirr_sim_step_check_t;

/* pirr_sim_capture_needs snapshots every entity's needs into dst, the
 * flat PIRR_MAX_ENTITIES * PIRR_NEED_COUNT array pirr_sim_check_step
 * reads back as prev_needs. */
static inline void
pirr_sim_capture_needs(const pirr_sim_t *sim, float *dst) {
    for (int i = 0; i < sim->ents.n; i++)
        for (int k = 0; k < PIRR_NEED_COUNT; k++)
            dst[i * PIRR_NEED_COUNT + k] = sim->ents.ents[i].needs.v[k];
}

/* pirr_sim_check_step folds one applied action into the invariant flags
 * of out (cleared on violation; init all to 1 first). a is already
 * applied; prev is the pre-step clock, prev_needs the pre-step needs
 * (flat PIRR_MAX_ENTITIES * PIRR_NEED_COUNT array); *cost_sum accumulates
 * the effective advances: turn == start + *cost_sum. */
void pirr_sim_check_step(const pirr_sim_t *sim, const pirr_action_t *a,
                         uint64_t prev, const float *prev_needs,
                         uint64_t *cost_sum, pirr_sim_step_check_t *out);

/* pirr_sim_step_checked steps the sim by a, then folds the per-step
 * invariants into chk (init all flags to 1); *cost_sum accumulates the
 * effective advances: turn == start + *cost_sum. */
void pirr_sim_step_checked(pirr_sim_t *sim, const pirr_action_t *a,
                           uint64_t *cost_sum, pirr_sim_step_check_t *chk);

#endif /* PIRR_SIM_H */
