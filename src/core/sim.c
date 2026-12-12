#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "rlk.h"

#include "sim.h"

#define DRINK_RESTORE 0.5f   /* thirst restored by one drink */

void
pirr_sim_init(pirr_sim_t *sim, uint64_t seed, pirr_world_buffers_t *buf) {
    assert(sim && buf);

    *sim = (pirr_sim_t){0};
    sim->seed = seed;
    sim->turn = PIRR_CLOCK_START_S;
    /* window not loaded by init: the spawn scan below probes fields
     * only, then the single sync loads the window on the spawn chunk
     * (one fill, not two) */
    pirr_world_init(&sim->world, seed, buf);

    sim->ents.ents = sim->ents_buf;
    sim->ents.cap  = PIRR_MAX_ENTITIES;
    sim->ents.n    = 0;
    /* Spawn on the coarse layer (flat land near water); fallback to the
     * world origin if the scan finds nothing. */
    int sx = 0, sy = 0;
    (void)pirr_world_spawn(&sim->world, &sx, &sy);
    pirr_world_sync(&sim->world, sx, sy, 0);
    int id = pirr_entity_push(&sim->ents, sx, sy);
    assert(id == PIRR_PLAYER_ID);
}

/* Ground roughness at (x, y): max altitude step to the E/S neighbors
 * above PIRR_ROUGH_SLOPE_M m per tile counts as steep. */
#define PIRR_ROUGH_SLOPE_M 30.0f

static int
ground_rough(const pirr_world_t *w, int x, int y) {
    const pirr_tile_vals_t *v = pirr_world_vals(w, x, y);
    if (!v)
        return 0;
    float g = 0.0f;
    const pirr_tile_vals_t *e = pirr_world_vals(w, x + 1, y);
    const pirr_tile_vals_t *s = pirr_world_vals(w, x, y + 1);
    if (e) {
        float d = v->altitude - e->altitude;
        g += d < 0.0f ? -d : d;
    }
    if (s) {
        float d = v->altitude - s->altitude;
        g += d < 0.0f ? -d : d;
    }
    return g >= PIRR_ROUGH_SLOPE_M;
}

/* Move entity id by (dx, dy). All-or-nothing: 1 if moved, 0 if the target
 * tile is outside the tilemap (blocked, position kept). */
static int
entity_move(const rlk_tilemap_t *tm, pirr_entity_list_t *l, int id,
            int dx, int dy) {
    assert(tm && l);
    pirr_entity_t *e = pirr_entity_get(l, id);
    assert(e);
    if (!rlk_tilemap_get(tm, e->base.x + dx, e->base.y + dy))
        return 0;
    e->base.x += dx;
    e->base.y += dy;
    return 1;
}

/* Write a modified copy of the tile under the player through the diff
 * layer; the player is always inside the loaded window. */
static void
set_player_tile(pirr_sim_t *sim, const pirr_entity_t *p, rlk_tile_t t) {
    /* no call inside assert: under -DNDEBUG the call would vanish */
    const rlk_err_t se = pirr_world_set(&sim->world, p->base.x, p->base.y, t);
    assert(se == RLK_OK);
}

/* Branch bed: branches laid under a `sleep` give insulation -- a condition
 * on the action, not a recipe. */
#define BED_BRANCHES    2
#define BED_COVER_BONUS 0.30f

/* Wound acquisition rolls (per-mille): a risky move under fatigue, or
 * felling hard wood with no stone (tool) in the pack. */
#define WOUND_MOVE_PM 30u
#define WOUND_CUT_PM  20u

/* Probe granularity (s) for the sleep cut at a P3 need. */
#define SLEEP_STEP_S 60u

static int
any_need_p3(const pirr_needs_t *n) {
    for (int k = 0; k < PIRR_NEED_COUNT; k++)
        if (pirr_need_tier(n->v[k]) >= 3)
            return 1;
    return 0;
}

/* Effective sleep duration: the full dt, or less when a need of the entity
 * reaches tier P3 (it wakes up critical). Probed on a copy of the needs in
 * SLEEP_STEP_S steps, so the real update runs exactly once. */
static uint64_t
sleep_effective_dt(const pirr_entity_t *p, const pirr_needs_ctx_t *ctx,
                   uint64_t dt) {
    pirr_needs_t probe = p->needs;
    uint64_t t = 0;
    while (t < dt && !any_need_p3(&probe)) {
        const uint64_t step = dt - t > SLEEP_STEP_S ? SLEEP_STEP_S : dt - t;
        pirr_needs_update(&probe, &p->wound, step, ctx);
        t += step;
    }
    return t;
}

static int
count_kind(const pirr_entity_t *p, uint8_t kind) {
    int n = 0;
    for (int i = 0; i < p->n_inv; i++)
        if (p->inv[i].kind == kind)
            n++;
    return n;
}

/* Remove up to n items of kind from the pack (compacts the list). */
static void
take_kind(pirr_entity_t *p, uint8_t kind, int n) {
    int w = 0;
    for (int i = 0; i < p->n_inv; i++) {
        if (n > 0 && p->inv[i].kind == kind) {
            n--;
            continue;
        }
        p->inv[w++] = p->inv[i];
    }
    p->n_inv = (uint8_t)w;
}

/* Per-action effects on the player and the tile under them: sets
 * sim->last_result and *did_move. */
static void
apply_action(pirr_sim_t *sim, pirr_action_t a, pirr_entity_t *p,
             int *did_move) {
    if (a.kind == PIRR_ACT_MOVE) {
        const rlk_tile_t *t =
            pirr_world_tile(&sim->world, p->base.x + a.dx, p->base.y + a.dy);
        if (t && pirr_tile_enterable(t->kind))
            *did_move = entity_move(&sim->world.tm, &sim->ents, PIRR_PLAYER_ID,
                                    a.dx, a.dy);
        sim->last_result = *did_move ? PIRR_RES_MOVED : PIRR_RES_MOVE_BLOCKED;
    } else if (a.kind == PIRR_ACT_WAIT) {
        sim->last_result = PIRR_RES_WAIT;
    } else if (a.kind == PIRR_ACT_PLACE) {
        sim->last_result = PIRR_RES_PLACED;
        const rlk_tile_t *t =
            pirr_world_tile(&sim->world, p->base.x, p->base.y);
        assert(t);   /* the player is always inside the loaded window */
        rlk_tile_t marked = *t;
        marked.flags |= PIRR_TILE_FLAG_MARKED;
        set_player_tile(sim, p, marked);
    } else if (a.kind == PIRR_ACT_DRINK) {
        if (pirr_world_water_adjacent(&sim->world, p->base.x, p->base.y)) {
            p->needs.v[PIRR_NEED_THIRST] += DRINK_RESTORE;
            if (p->needs.v[PIRR_NEED_THIRST] > 1.0f)
                p->needs.v[PIRR_NEED_THIRST] = 1.0f;
            sim->last_result = PIRR_RES_DRUNK;
        } else {
            sim->last_result = PIRR_RES_DRINK_BLOCKED;
        }
    } else if (a.kind == PIRR_ACT_TAKE) {
        pirr_item_t y[PIRR_INV_CAP];
        const int n = pirr_tile_yield(&sim->world, p->base.x, p->base.y,
                                      y, PIRR_INV_CAP);
        if (n > 0 && pirr_entity_add(p, y, n) == n) {
            sim->last_result = PIRR_RES_TOOK;
            const rlk_tile_t *t =
                pirr_world_tile(&sim->world, p->base.x, p->base.y);
            assert(t);
            rlk_tile_t h = *t;
            h.flags |= PIRR_TILE_FLAG_HARVESTED;
            set_player_tile(sim, p, h);
        } else {
            sim->last_result = PIRR_RES_TAKE_BLOCKED;
        }
    } else if (a.kind == PIRR_ACT_CUT) {
        pirr_item_t y[PIRR_INV_CAP];
        const int n = pirr_tile_fell(&sim->world, p->base.x, p->base.y,
                                     y, PIRR_INV_CAP);
        if (n > 0 && pirr_entity_add(p, y, n) == n) {
            sim->last_result = PIRR_RES_CUT;
            const rlk_tile_t *t =
                pirr_world_tile(&sim->world, p->base.x, p->base.y);
            assert(t);
            rlk_tile_t g = *t;
            g.kind = PIRR_TILE_GRASS;   /* felled: forest becomes grass */
            set_player_tile(sim, p, g);
            /* hard material without a tool (stone) in the pack can cut */
            if (count_kind(p, PIRR_ITEM_STONE) == 0)
                pirr_wound_roll(sim->seed, sim->turn, PIRR_PLAYER_ID,
                                WOUND_CUT_PM, &p->wound);
        } else {
            sim->last_result = PIRR_RES_CUT_BLOCKED;
        }
    } else if (a.kind == PIRR_ACT_CLEAN) {
        /* care at the water's edge: a fresh wound is cleaned (an infected
         * one is beyond it; blocked without a wound, but the action still
         * costs its time) */
        if (pirr_world_water_adjacent(&sim->world, p->base.x, p->base.y) &&
            p->wound.severity > 0) {
            if (p->wound.state == PIRR_WOUND_FRESH)
                p->wound.state = PIRR_WOUND_CLEANED;
            sim->last_result = PIRR_RES_CLEANED;
        } else {
            sim->last_result = PIRR_RES_CLEAN_BLOCKED;
        }
    } else if (a.kind == PIRR_ACT_REST) {
        sim->last_result = PIRR_RES_RESTED;
    } else if (a.kind == PIRR_ACT_SLEEP) {
        sim->last_result = PIRR_RES_SLEPT;
    } else {
        assert(a.kind == PIRR_ACT_EAT);
        if (a.arg < p->n_inv && p->inv[a.arg].nutrition > 0.0f) {
            p->needs.v[PIRR_NEED_HUNGER] += p->inv[a.arg].nutrition;
            if (p->needs.v[PIRR_NEED_HUNGER] > 1.0f)
                p->needs.v[PIRR_NEED_HUNGER] = 1.0f;
            memmove(&p->inv[a.arg], &p->inv[a.arg + 1],
                    (size_t)(p->n_inv - a.arg - 1) * sizeof(pirr_item_t));
            p->n_inv--;
            sim->last_result = PIRR_RES_ATE;
        } else {
            sim->last_result = PIRR_RES_EAT_BLOCKED;
        }
    }
}

/* Every entity ages by dt_eff: needs drain, wounds progress (fresh ->
 * infected -> worse), and an entity dies when a reservoir hits 0 (cold,
 * thirst, hunger, exhaustion) or an infected wound at the severity cap
 * worsens.
 * The player's activity is the action itself, and the pack weighs on the
 * mover. */
static void
age_entities(pirr_sim_t *sim, uint64_t dt_eff, const pirr_needs_ctx_t *ctx,
             int resting, int did_move) {
    for (int i = 0; i < sim->ents.n; i++) {
        pirr_entity_t *e = &sim->ents.ents[i];
        pirr_needs_ctx_t ec = *ctx;
        ec.tile = pirr_world_vals(&sim->world, e->base.x, e->base.y);
        ec.active = i == PIRR_PLAYER_ID && did_move;
        ec.resting = i == PIRR_PLAYER_ID && resting;
        ec.load01 = pirr_entity_mass(e) / PIRR_CARRY_LIMIT_KG;
        pirr_needs_update(&e->needs, &e->wound, dt_eff, &ec);
        if (!e->dead) {
            uint8_t cause = pirr_wound_update(&e->wound, sim->seed,
                                              sim->turn, i, dt_eff,
                                              ec.resting);
            if (cause == PIRR_DEATH_NONE) {
                if (e->needs.v[PIRR_NEED_WARMTH] <= 0.0f)
                    cause = PIRR_DEATH_COLD;
                else if (e->needs.v[PIRR_NEED_THIRST] <= 0.0f)
                    cause = PIRR_DEATH_THIRST;
                else if (e->needs.v[PIRR_NEED_HUNGER] <= 0.0f)
                    cause = PIRR_DEATH_HUNGER;
                else if (e->needs.v[PIRR_NEED_FATIGUE] <= 0.0f)
                    cause = PIRR_DEATH_EXHAUSTION;
            }
            if (cause != PIRR_DEATH_NONE) {
                e->dead = 1;
                e->dead_cause = cause;
            }
        }
    }
}

int
pirr_sim_apply(pirr_sim_t *sim, pirr_action_t a) {
    assert(sim);

    if (a.kind == PIRR_ACT_NONE)
        return 0;   /* not a game action: no move, clock unchanged */

    sim->result_seq++;
    sim->last_result = PIRR_RES_NONE;
    const uint64_t dt = pirr_action_cost(&a);
    pirr_entity_t *p = pirr_entity_get(&sim->ents, PIRR_PLAYER_ID);
    assert(p);
    if (p->dead) {
        sim->turn += dt;   /* the clock keeps running; nothing else happens */
        return 0;
    }

    /* Rest/sleep context; a sleep lays BED_BRANCHES pack branches as a bed
     * for BED_COVER_BONUS insulation (only if the sleep actually happens). */
    const int resting = a.kind == PIRR_ACT_REST || a.kind == PIRR_ACT_SLEEP;
    const int have_bed = a.kind == PIRR_ACT_SLEEP &&
                         count_kind(p, PIRR_ITEM_BRANCH) >= BED_BRANCHES;
    pirr_needs_ctx_t ctx = {
        .tile = pirr_world_vals(&sim->world, p->base.x, p->base.y),
        .active = 0,
        .resting = resting,
        .load01 = pirr_entity_mass(p) / PIRR_CARRY_LIMIT_KG,
        .cover_bonus = have_bed ? BED_COVER_BONUS : 0.0f,
    };

    /* A sleep is cut short when a need reaches P3; every other action is
     * atomic and always costs its full time. */
    uint64_t dt_eff = dt;
    if (a.kind == PIRR_ACT_SLEEP)
        dt_eff = sleep_effective_dt(p, &ctx, dt);
    if (a.kind == PIRR_ACT_SLEEP && dt_eff > 0 && have_bed)
        take_kind(p, PIRR_ITEM_BRANCH, BED_BRANCHES);
    sim->turn += dt_eff;

    int did_move = 0;
    apply_action(sim, a, p, &did_move);

    /* A successful move under strain can wound the player. */
    if (did_move) {
        const pirr_tile_vals_t *v =
            pirr_world_vals(&sim->world, p->base.x, p->base.y);
        if (pirr_move_risky(&p->needs, v,
                            ground_rough(&sim->world, p->base.x, p->base.y)))
            pirr_wound_roll(sim->seed, sim->turn, PIRR_PLAYER_ID,
                            WOUND_MOVE_PM, &p->wound);
    }
    /* Every entity ages by the effective duration. */
    if (dt_eff > 0)
        age_entities(sim, dt_eff, &ctx, resting, did_move);

    /* Sync the window on the player and stamp the visit time on the clock
     * (cheap no-op when the window does not move). */
    pirr_world_sync(&sim->world, p->base.x, p->base.y, sim->turn);
    return did_move;
}

pirr_action_t
pirr_context_action(pirr_sim_t *sim, int ent_id) {
    assert(sim);
    if (ent_id < 0 || ent_id >= sim->ents.n)
        return PIRR_ACTION_NONE;
    const pirr_entity_t *e = &sim->ents.ents[(size_t)ent_id];
    if (e->dead)
        return PIRR_ACTION_NONE;
    if (pirr_world_water_adjacent(&sim->world, e->base.x, e->base.y))
        return PIRR_ACTION_DRINK;
    const rlk_tile_t *t = pirr_world_tile(&sim->world, e->base.x, e->base.y);
    if (t && t->kind == PIRR_TILE_FOREST)
        return PIRR_ACTION_CUT;
    pirr_item_t y[PIRR_INV_CAP];
    if (pirr_tile_yield(&sim->world, e->base.x, e->base.y, y, PIRR_INV_CAP) > 0)
        return PIRR_ACTION_TAKE;
    return PIRR_ACTION_NONE;
}

/* Sim save section, written before the world sections: magic, version,
 * seed, clock, entity count, then per entity (x, y, needs, wound, dead,
 * dead_cause, inventory). Little-endian via rlk serialize.h,
 * portable across machines. v2: the clock is in seconds (v1 stored action
 * counts). v3: entities carry needs and wounds. v4: entities carry an
 * inventory. v5: entities carry a dead flag. v6: the wound is a
 * severity/dirty/infected state and the death cause is stored. v7:
 * little-endian fields. v8: the wound is a state + severity pair. */
#define SIM_SAVE_MAGIC   0x5053494Du   /* "PSIM" */
#define SIM_SAVE_VERSION 8u

rlk_err_t
pirr_sim_save(const pirr_sim_t *sim, FILE *f) {
    assert(sim && f);
    if (!rlk_serialize_write_u32(f, SIM_SAVE_MAGIC) ||
        !rlk_serialize_write_u32(f, SIM_SAVE_VERSION) ||
        !rlk_serialize_write_u64(f, sim->seed) ||
        !rlk_serialize_write_u64(f, sim->turn) ||
        !rlk_serialize_write_u32(f, (uint32_t)sim->ents.n))
        return RLK_E_INVALID;
    for (int i = 0; i < sim->ents.n; i++) {
        const pirr_entity_t *e = &sim->ents.ents[i];
        if (!rlk_serialize_write_i32(f, e->base.x) ||
            !rlk_serialize_write_i32(f, e->base.y))
            return RLK_E_INVALID;
        for (int k = 0; k < PIRR_NEED_COUNT; k++)
            if (!rlk_serialize_write_float(f, e->needs.v[k]))
                return RLK_E_INVALID;
        if (!rlk_serialize_write_u8(f, e->wound.state) ||
            !rlk_serialize_write_u8(f, e->wound.severity) ||
            !rlk_serialize_write_u8(f, e->dead) ||
            !rlk_serialize_write_u8(f, e->dead_cause) ||
            !rlk_serialize_write_u8(f, e->n_inv))
            return RLK_E_INVALID;
        for (int k = 0; k < e->n_inv; k++)
            if (!rlk_serialize_write_u8(f, e->inv[k].kind) ||
                !rlk_serialize_write_float(f, e->inv[k].mass_kg) ||
                !rlk_serialize_write_float(f, e->inv[k].nutrition))
                return RLK_E_INVALID;
    }
    return pirr_world_save(&sim->world, f);
}

rlk_err_t
pirr_sim_load(pirr_sim_t *sim, FILE *f) {
    assert(sim && f);
    uint32_t magic, version, n;
    uint64_t seed, turn;
    if (!rlk_serialize_read_u32(f, &magic) || magic != SIM_SAVE_MAGIC ||
        !rlk_serialize_read_u32(f, &version) || version != SIM_SAVE_VERSION ||
        !rlk_serialize_read_u64(f, &seed) || seed != sim->seed ||
        !rlk_serialize_read_u64(f, &turn) ||
        !rlk_serialize_read_u32(f, &n) || n == 0 || n > (uint32_t)sim->ents.cap)
        return RLK_E_INVALID;
    sim->turn = turn;
    sim->ents.n = (int)n;
    for (uint32_t i = 0; i < n; i++) {
        int32_t x, y;
        uint8_t n_inv, dead, dead_cause;
        pirr_entity_t e;
        if (!rlk_serialize_read_i32(f, &x) ||
            !rlk_serialize_read_i32(f, &y))
            return RLK_E_INVALID;
        for (int k = 0; k < PIRR_NEED_COUNT; k++)
            if (!rlk_serialize_read_float(f, &e.needs.v[k]))
                return RLK_E_INVALID;
        if (!rlk_serialize_read_u8(f, &e.wound.state) ||
            !rlk_serialize_read_u8(f, &e.wound.severity) ||
            !rlk_serialize_read_u8(f, &dead) ||
            !rlk_serialize_read_u8(f, &dead_cause) ||
            !rlk_serialize_read_u8(f, &n_inv) ||
            n_inv > PIRR_INV_CAP || dead > 1 ||
            e.wound.state >= PIRR_WOUND_COUNT ||
            e.wound.severity > PIRR_WOUND_SEV_MAX ||
            (e.wound.state == PIRR_WOUND_NONE) != (e.wound.severity == 0) ||
            dead_cause >= PIRR_DEATH_COUNT ||
            (dead ? dead_cause == PIRR_DEATH_NONE
                  : dead_cause != PIRR_DEATH_NONE))
            return RLK_E_INVALID;
        e.base.x = x;
        e.base.y = y;
        e.dead = dead;
        e.dead_cause = dead_cause;
        e.n_inv = n_inv;
        for (uint32_t k = 0; k < n_inv; k++) {
            uint8_t kind;
            if (!rlk_serialize_read_u8(f, &kind) ||
                !rlk_serialize_read_float(f, &e.inv[k].mass_kg) ||
                !rlk_serialize_read_float(f, &e.inv[k].nutrition) ||
                kind >= PIRR_ITEM_COUNT)
                return RLK_E_INVALID;
            e.inv[k].kind = kind;
        }
        sim->ents.ents[i] = e;
    }
    const rlk_err_t e = pirr_world_load(&sim->world, f);
    if (e != RLK_OK)
        return e;
    pirr_entity_t *p = pirr_entity_get(&sim->ents, PIRR_PLAYER_ID);
    assert(p);
    pirr_world_sync(&sim->world, p->base.x, p->base.y, sim->turn);
    return RLK_OK;
}

static uint64_t
fold_f32(uint64_t h, float f) {
    uint32_t bits;
    memcpy(&bits, &f, sizeof(bits));
    return rlk_hash_sub(h, bits);
}

uint64_t
pirr_sim_hash(const pirr_sim_t *sim) {
    assert(sim);

    uint64_t h = rlk_hash_sub(sim->seed, 0x51ULL);
    h = rlk_hash_sub(h, sim->turn);
    h = rlk_hash_sub(h, (uint64_t)sim->ents.n);
    for (int i = 0; i < sim->ents.n; i++) {
        const pirr_entity_t *e = &sim->ents.ents[i];
        h = rlk_hash_sub(h, (uint64_t)(uint32_t)e->base.x);
        h = rlk_hash_sub(h, (uint64_t)(uint32_t)e->base.y);
        for (int k = 0; k < PIRR_NEED_COUNT; k++)
            h = fold_f32(h, e->needs.v[k]);
        h = rlk_hash_sub(h, e->wound.state);
        h = rlk_hash_sub(h, e->wound.severity);
        h = rlk_hash_sub(h, e->dead);
        h = rlk_hash_sub(h, e->dead_cause);
        h = rlk_hash_sub(h, e->n_inv);
        for (int k = 0; k < e->n_inv; k++) {
            h = rlk_hash_sub(h, e->inv[k].kind);
            h = fold_f32(h, e->inv[k].mass_kg);
            h = fold_f32(h, e->inv[k].nutrition);
        }
    }

    /* The loaded window is a pure function of the player position, so
     * folding its origin, tiles and values keeps the hash a pure function
     * of (seed, action log). */
    const rlk_tilemap_t *tm = &sim->world.tm;
    h = rlk_hash_sub(h, (uint64_t)(uint32_t)tm->origin_x);
    h = rlk_hash_sub(h, (uint64_t)(uint32_t)tm->origin_y);
    const int n = tm->w * tm->h;
    const rlk_tile_t *t = tm->tiles;
    for (int i = 0; i < n; i++) {
        h = rlk_hash_sub(h, t[i].kind);
        h = rlk_hash_sub(h, t[i].flags);
        h = rlk_hash_sub(h, t[i].biome);
        h = rlk_hash_sub(h, t[i].variant);
        h = rlk_hash_sub(h, t[i].depth);
    }

    const pirr_tile_vals_t *v = sim->world.vals;
    for (int i = 0; i < n; i++) {
        h = fold_f32(h, v[i].altitude);
        h = fold_f32(h, v[i].humidity);
        h = fold_f32(h, v[i].temperature);
        h = fold_f32(h, v[i].fertility);
        h = fold_f32(h, v[i].cover);
    }
    return h;
}

int
pirr_sim_entities_inside_window(const pirr_sim_t *sim) {
    for (int i = 0; i < sim->ents.n; i++) {
        const pirr_entity_t *e = &sim->ents.ents[i];
        if (!rlk_tilemap_get(&sim->world.tm, e->base.x, e->base.y))
            return 0;
    }
    return 1;
}

int
pirr_sim_needs_in_bounds(const pirr_sim_t *sim) {
    int ok = 1;
    for (int i = 0; i < sim->ents.n; i++) {
        const pirr_needs_t *nd = &sim->ents.ents[i].needs;
        for (int k = 0; k < PIRR_NEED_COUNT; k++)
            if (!(nd->v[k] >= 0.0f && nd->v[k] <= 1.0f))
                ok = 0;
    }
    return ok;
}

void
pirr_sim_check_step(const pirr_sim_t *sim, const pirr_action_t *a,
                    uint64_t prev, const float *prev_needs,
                    uint64_t *cost_sum, pirr_sim_step_check_t *out) {
    assert(sim && a && prev_needs && cost_sum && out);

    const uint64_t d = sim->turn - prev;
    const uint64_t nominal = pirr_action_cost(a);
    if (d > nominal || (d != nominal && a->kind != PIRR_ACT_SLEEP))
        out->cost_ok = 0;
    *cost_sum += d;
    if (!pirr_sim_entities_inside_window(sim))
        out->entities_ok = 0;
    if (!pirr_sim_needs_in_bounds(sim))
        out->needs_ok = 0;
    for (int e = 0; e < sim->ents.n; e++) {
        const float *pn = prev_needs + (size_t)e * PIRR_NEED_COUNT;
        const pirr_needs_t *nn = &sim->ents.ents[e].needs;
        for (int k = 0; k < PIRR_NEED_COUNT; k++) {
            if (nn->v[k] <= pn[k] + 1e-6f)
                continue;
            const int allowed = k == PIRR_NEED_WARMTH
                || (k == PIRR_NEED_THIRST && a->kind == PIRR_ACT_DRINK)
                || (k == PIRR_NEED_HUNGER && a->kind == PIRR_ACT_EAT)
                || (k == PIRR_NEED_FATIGUE && (a->kind == PIRR_ACT_REST
                                                || a->kind == PIRR_ACT_SLEEP));
            if (!allowed)
                out->needs_mono_ok = 0;
        }
    }
}
