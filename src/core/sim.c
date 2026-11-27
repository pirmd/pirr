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

int
pirr_sim_apply(pirr_sim_t *sim, pirr_action_t a) {
    assert(sim);

    if (a.kind == PIRR_ACT_NONE)
        return 0;   /* not a game action: no move, clock unchanged */

    const uint64_t dt = pirr_action_cost(a.kind);
    sim->turn += dt;
    pirr_entity_t *p = pirr_entity_get(&sim->ents, PIRR_PLAYER_ID);
    assert(p);
    int did_move = 0;
    if (a.kind == PIRR_ACT_MOVE) {
        const rlk_tile_t *t =
            pirr_world_tile(&sim->world, p->base.x + a.dx, p->base.y + a.dy);
        if (t && pirr_tile_enterable(t->type))
            did_move = entity_move(&sim->world.tm, &sim->ents, PIRR_PLAYER_ID,
                                   a.dx, a.dy);
    } else if (a.kind == PIRR_ACT_WAIT) {
        /* costs its time on the clock, no movement */
    } else if (a.kind == PIRR_ACT_PLACE) {
        rlk_tile_t *t = pirr_world_tile(&sim->world, p->base.x, p->base.y);
        assert(t);   /* the player is always inside the loaded window */
        rlk_tile_t marked = *t;
        marked.flags |= PIRR_TILE_FLAG_MARKED;
        set_player_tile(sim, p, marked);
    } else if (a.kind == PIRR_ACT_DRINK) {
        if (pirr_tile_water_adjacent(&sim->world, p->base.x, p->base.y)) {
            p->needs.v[PIRR_NEED_THIRST] += PIRR_DRINK_RESTORE;
            if (p->needs.v[PIRR_NEED_THIRST] > 1.0f)
                p->needs.v[PIRR_NEED_THIRST] = 1.0f;
        }
    } else if (a.kind == PIRR_ACT_TAKE) {
        pirr_item_t y[PIRR_INV_CAP];
        const int n = pirr_tile_yield(&sim->world, p->base.x, p->base.y,
                                      y, PIRR_INV_CAP);
        if (n > 0 && pirr_entity_add(p, y, n) == n) {
            rlk_tile_t *t = pirr_world_tile(&sim->world, p->base.x, p->base.y);
            assert(t);
            rlk_tile_t h = *t;
            h.flags |= PIRR_TILE_FLAG_HARVESTED;
            set_player_tile(sim, p, h);
        }
    } else if (a.kind == PIRR_ACT_CUT) {
        pirr_item_t y[PIRR_INV_CAP];
        const int n = pirr_tile_fell(&sim->world, p->base.x, p->base.y,
                                     y, PIRR_INV_CAP);
        if (n > 0 && pirr_entity_add(p, y, n) == n) {
            rlk_tile_t *t = pirr_world_tile(&sim->world, p->base.x, p->base.y);
            assert(t);
            rlk_tile_t g = *t;
            g.type = PIRR_TILE_GRASS;   /* felled: forest becomes grass */
            set_player_tile(sim, p, g);
        }
    } else {
        assert(a.kind == PIRR_ACT_EAT);
        if (a.arg < p->inv_n && p->inv[a.arg].nutrition > 0.0f) {
            p->needs.v[PIRR_NEED_HUNGER] += p->inv[a.arg].nutrition;
            if (p->needs.v[PIRR_NEED_HUNGER] > 1.0f)
                p->needs.v[PIRR_NEED_HUNGER] = 1.0f;
            memmove(&p->inv[a.arg], &p->inv[a.arg + 1],
                    (size_t)(p->inv_n - a.arg - 1) * sizeof(pirr_item_t));
            p->inv_n--;
        }
    }
    /* A successful move under strain can wound the player. */
    if (did_move) {
        const pirr_tile_vals_t *v =
            pirr_world_vals(&sim->world, p->base.x, p->base.y);
        if (pirr_move_risky(&p->needs, v,
                            ground_rough(&sim->world, p->base.x, p->base.y)))
            p->wound = pirr_wound_roll(sim->seed, sim->turn, PIRR_PLAYER_ID,
                                       p->wound);
    }
    /* Every entity ages by the cost of the action; the player's activity
     * is the action itself, and the pack weighs on the mover. */
    for (int i = 0; i < sim->ents.n; i++) {
        pirr_entity_t *e = &sim->ents.ents[i];
        const pirr_tile_vals_t *v =
            pirr_world_vals(&sim->world, e->base.x, e->base.y);
        const float load = pirr_entity_mass(e) / PIRR_CARRY_LIMIT_KG;
        pirr_needs_update(&e->needs, e->wound, dt, v,
                          i == PIRR_PLAYER_ID && a.kind == PIRR_ACT_MOVE, load);
    }
    /* Sync the window on the player and stamp the visit time on the clock
     * (cheap no-op when the window does not move). */
    pirr_world_sync(&sim->world, p->base.x, p->base.y, sim->turn);
    return did_move;
}

/* Sim save section, written before the world sections: magic, version,
 * seed, clock, entity count, then per entity (x, y, needs, wound,
 * inventory). Native-endian, same-machine. v2: the clock is in seconds
 * (v1 stored action counts). v3: entities carry needs and wounds.
 * v4: entities carry an inventory. */
#define SIM_SAVE_MAGIC   0x5053494Du   /* "PSIM" */
#define SIM_SAVE_VERSION 4u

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
        const uint32_t inv_n = e->inv_n;
        if (!pirr_write_all(f, &x, sizeof x) ||
            !pirr_write_all(f, &y, sizeof y) ||
            !pirr_write_all(f, e->needs.v, sizeof e->needs.v) ||
            !pirr_write_all(f, &e->wound, sizeof e->wound) ||
            !pirr_write_all(f, &inv_n, sizeof inv_n))
            return RLK_E_INVALID;
        for (int k = 0; k < e->inv_n; k++) {
            const uint8_t kind = e->inv[k].kind;
            if (!pirr_write_all(f, &kind, sizeof kind) ||
                !pirr_write_all(f, &e->inv[k].mass_kg, sizeof(float)) ||
                !pirr_write_all(f, &e->inv[k].nutrition, sizeof(float)))
                return RLK_E_INVALID;
        }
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
        uint32_t inv_n;
        pirr_entity_t e;
        if (!pirr_read_all(f, &x, sizeof x) ||
            !pirr_read_all(f, &y, sizeof y) ||
            !pirr_read_all(f, e.needs.v, sizeof e.needs.v) ||
            !pirr_read_all(f, &e.wound, sizeof e.wound) ||
            !pirr_read_all(f, &inv_n, sizeof inv_n) ||
            inv_n > PIRR_INV_CAP)
            return RLK_E_INVALID;
        e.base.x = x;
        e.base.y = y;
        e.inv_n = (uint8_t)inv_n;
        for (uint32_t k = 0; k < inv_n; k++) {
            uint8_t kind;
            if (!pirr_read_all(f, &kind, sizeof kind) ||
                !pirr_read_all(f, &e.inv[k].mass_kg, sizeof(float)) ||
                !pirr_read_all(f, &e.inv[k].nutrition, sizeof(float)) ||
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
        h = rlk_hash_sub(h, e->wound);
        h = rlk_hash_sub(h, e->inv_n);
        for (int k = 0; k < e->inv_n; k++) {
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
