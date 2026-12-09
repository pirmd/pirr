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

/* Outcome of the last applied action, for UI feedback (the message line).
 * Transient: pirr_sim_hash and pirr_sim_save fold/write their fields
 * explicitly, so these two never affect the state hash, the save format
 * or the action log. */
typedef enum {
    PIRR_RES_NONE = 0,   /* PIRR_ACT_NONE, or applied while dead */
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
    uint64_t  turn;   /* action clock in seconds, starts at PIRR_CLOCK_START_S */
    pirr_world_t       world;
    pirr_entity_t      ents_buf[PIRR_MAX_ENTITIES];
    pirr_entity_list_t ents;
    uint8_t   last_result;  /* pirr_result_t of the last pirr_sim_apply */
    uint32_t  result_seq;   /* bumped on each apply; lets the UI post once */
} pirr_sim_t;

/* Init: infinite chunked world from seed, player spawned via
 * pirr_world_spawn (flat land near water), loaded window synced on the
 * spawn chunk. buf is caller-provided and borrowed (see pirr_world_init). */
void pirr_sim_init(pirr_sim_t *sim, uint64_t seed, pirr_world_buffers_t *buf);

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
 * PIRR_ACT_NONE is a no-op. Every applied action records its outcome in
 * last_result and bumps result_seq (transient UI feedback, see above).
 * Returns 1 if the player moved, else 0. */
int pirr_sim_apply(pirr_sim_t *sim, pirr_action_t a);

/* Contextual action query (read-only): the action the contextual key would
 * produce for entity ent_id standing here -- DRINK if a neighbour tile is
 * water, else CUT on a forest tile, else TAKE if the tile yields pickables,
 * else NONE. Same precedence as the interactive key. */
pirr_action_t pirr_context_action(pirr_sim_t *sim, int ent_id);

/* Deterministic state hash: folds seed, clock, entities (position, needs,
 * wound, dead flag and cause, inventory), tiles and values. */
uint64_t pirr_sim_hash(const pirr_sim_t *sim);

/* Serialize the whole sim to f / load it back: a pirr section (magic,
 * version, seed, clock, entities) then pirr_world_save's sections.
 * pirr_sim_load expects sim initialized by pirr_sim_init with the same
 * seed (checked, else RLK_E_INVALID), then restores clock, entities and
 * world, and re-syncs the window on the player. A roundtrip preserves
 * pirr_sim_hash. Little-endian format (rlk serialize.h), portable across
 * machines. */
rlk_err_t pirr_sim_save(const pirr_sim_t *sim, FILE *f);
rlk_err_t pirr_sim_load(pirr_sim_t *sim, FILE *f);

/* Debug invariants over the sim state, checked per applied action by the
 * binaries and the fuzz harness: every entity stands on a tile inside the
 * loaded window, and every need stays in [0,1] (needs may rise: drink/eat
 * restore thirst/hunger). */
int pirr_sim_entities_inside_window(const pirr_sim_t *sim);
int pirr_sim_needs_in_bounds(const pirr_sim_t *sim);

/* Per-step debug invariants over one applied action. */
typedef struct {
    int cost_ok;       /* advance <= action cost (SLEEP may fall short) */
    int entities_ok;   /* pirr_sim_entities_inside_window */
    int needs_ok;      /* pirr_sim_needs_in_bounds */
    int needs_mono_ok; /* needs only decrease, except warmth relaxes toward its
                          equilibrium and DRINK/EAT/REST/SLEEP restore theirs */
} pirr_sim_step_check_t;

/* Fold one applied action into the invariant flags of out: flags are
 * cleared on violation, init them all to 1 before the first step. a must
 * already be applied to sim; prev is the clock before the apply; prev_needs
 * holds every entity's needs before the apply (flat PIRR_MAX_ENTITIES *
 * PIRR_NEED_COUNT array); *cost_sum accumulates the effective advances, so
 * the clock invariant is turn == start + *cost_sum. */
void pirr_sim_check_step(const pirr_sim_t *sim, const pirr_action_t *a,
                         uint64_t prev, const float *prev_needs,
                         uint64_t *cost_sum, pirr_sim_step_check_t *out);

#endif /* PIRR_SIM_H */
