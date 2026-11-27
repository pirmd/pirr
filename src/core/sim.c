#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "rlk.h"

#include "io_util.h"
#include "sim.h"

void
pirr_sim_init(pirr_sim_t *sim, uint64_t seed,
              rlk_tile_t *tile_buf, pirr_tile_vals_t *vals_buf,
              pirr_chunk_rec_t *sum_buf) {
    assert(sim && tile_buf && vals_buf && sum_buf);

    *sim = (pirr_sim_t){0};
    sim->seed = seed;
    sim->turn = PIRR_CLOCK_START_S;
    pirr_world_init(&sim->world, seed, tile_buf, vals_buf, sum_buf);

    sim->ents.ents = sim->ents_buf;
    sim->ents.cap  = PIRR_MAX_ENTITIES;
    sim->ents.n    = 0;
    /* Spawn on the macro layer (flat land near water); fallback to the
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

int
pirr_sim_apply(pirr_sim_t *sim, pirr_action_t a) {
    assert(sim);

    if (a.kind == PIRR_ACT_NONE)
        return 0;   /* not a game action: no move, clock unchanged */

    const uint64_t dt = pirr_action_cost(a.kind);
    sim->turn += dt;
    pirr_entity_t *p = pirr_entity_get(&sim->ents, PIRR_PLAYER_ID);
    assert(p);
    int moved = 1;
    if (a.kind == PIRR_ACT_MOVE) {
        moved = 0;
        const rlk_tile_t *t =
            pirr_world_tile(&sim->world, p->base.x + a.dx, p->base.y + a.dy);
        if (t && pirr_tile_enterable(t->type))
            moved = pirr_entity_move(&sim->world.tm, &sim->ents, PIRR_PLAYER_ID,
                                     a.dx, a.dy);
    } else if (a.kind == PIRR_ACT_WAIT) {
        /* costs its time on the clock, no movement */
    } else {
        assert(a.kind == PIRR_ACT_PLACE);
        rlk_tile_t *t = pirr_world_tile(&sim->world, p->base.x, p->base.y);
        assert(t);   /* the player is always inside the loaded window */
        rlk_tile_t marked = *t;
        marked.flags |= PIRR_TILE_FLAG_MARKED;
        /* no call inside assert: under -DNDEBUG the call would vanish */
        const rlk_err_t se =
            pirr_world_set(&sim->world, p->base.x, p->base.y, marked);
        assert(se == RLK_OK);
        moved = 0;
    }
    /* A successful move under strain can wound the player. */
    if (moved && a.kind == PIRR_ACT_MOVE) {
        const pirr_tile_vals_t *v =
            pirr_world_vals(&sim->world, p->base.x, p->base.y);
        if (pirr_move_risky(&p->needs, v,
                            ground_rough(&sim->world, p->base.x, p->base.y)))
            p->wound = pirr_wound_roll(sim->seed, sim->turn, PIRR_PLAYER_ID,
                                       p->wound);
    }
    /* Every entity ages by the cost of the action; the player's activity
     * is the action itself. */
    for (int i = 0; i < sim->ents.n; i++) {
        pirr_entity_t *e = &sim->ents.ents[i];
        const pirr_tile_vals_t *v =
            pirr_world_vals(&sim->world, e->base.x, e->base.y);
        pirr_needs_update(&e->needs, e->wound, dt, v,
                          i == PIRR_PLAYER_ID && a.kind == PIRR_ACT_MOVE);
    }
    /* Sync the window on the player and stamp the visit time on the clock
     * (cheap no-op when the window does not move). */
    pirr_world_sync(&sim->world, p->base.x, p->base.y, sim->turn);
    return moved;
}

/* Sim save section, written before the world sections: magic, version,
 * seed, clock, entity count, then per entity (x, y, needs, wound).
 * Native-endian, same-machine. v2: the clock is in seconds (v1 stored
 * action counts). v3: entities carry needs and wounds. */
#define SIM_SAVE_MAGIC   0x5053494Du   /* "PSIM" */
#define SIM_SAVE_VERSION 3u

rlk_err_t
pirr_sim_save(const pirr_sim_t *sim, FILE *f) {
    assert(sim && f);
    const uint32_t magic = SIM_SAVE_MAGIC, version = SIM_SAVE_VERSION;
    const uint32_t n = (uint32_t)sim->ents.n;
    if (!pirr_write_all(f, &magic, sizeof magic) ||
        !pirr_write_all(f, &version, sizeof version) ||
        !pirr_write_all(f, &sim->seed, sizeof sim->seed) ||
        !pirr_write_all(f, &sim->turn, sizeof sim->turn) ||
        !pirr_write_all(f, &n, sizeof n))
        return RLK_E_INVALID;
    for (int i = 0; i < sim->ents.n; i++) {
        const pirr_entity_t *e = &sim->ents.ents[i];
        const int32_t x = e->base.x, y = e->base.y;
        if (!pirr_write_all(f, &x, sizeof x) ||
            !pirr_write_all(f, &y, sizeof y) ||
            !pirr_write_all(f, e->needs.v, sizeof e->needs.v) ||
            !pirr_write_all(f, &e->wound, sizeof e->wound))
            return RLK_E_INVALID;
    }
    return pirr_world_save(&sim->world, f);
}

rlk_err_t
pirr_sim_load(pirr_sim_t *sim, FILE *f) {
    assert(sim && f);
    uint32_t magic, version, n;
    uint64_t seed, turn;
    if (!pirr_read_all(f, &magic, sizeof magic) || magic != SIM_SAVE_MAGIC ||
        !pirr_read_all(f, &version, sizeof version) || version != SIM_SAVE_VERSION ||
        !pirr_read_all(f, &seed, sizeof seed) || seed != sim->seed ||
        !pirr_read_all(f, &turn, sizeof turn) ||
        !pirr_read_all(f, &n, sizeof n) || n == 0 || n > (uint32_t)sim->ents.cap)
        return RLK_E_INVALID;
    sim->turn = turn;
    sim->ents.n = (int)n;
    for (uint32_t i = 0; i < n; i++) {
        int32_t x, y;
        pirr_entity_t e;
        if (!pirr_read_all(f, &x, sizeof x) ||
            !pirr_read_all(f, &y, sizeof y) ||
            !pirr_read_all(f, e.needs.v, sizeof e.needs.v) ||
            !pirr_read_all(f, &e.wound, sizeof e.wound))
            return RLK_E_INVALID;
        e.base.x = x;
        e.base.y = y;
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
        h = rlk_hash_sub(h, e->wound);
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
        h = rlk_hash_sub(h, t[i].type);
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
