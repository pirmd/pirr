#include <assert.h>
#include <string.h>

#include "rlk.h"

#include "sim.h"

void
pirr_sim_init(pirr_sim_t *sim, uint64_t seed,
              rlk_tile_t *tile_buf, pirr_tile_vals_t *vals_buf,
              pirr_chunk_rec_t *sum_buf) {
    assert(sim && tile_buf && vals_buf && sum_buf);

    *sim = (pirr_sim_t){0};
    sim->seed = seed;
    sim->turn = 0;
    pirr_world_init(&sim->world, seed, tile_buf, vals_buf, sum_buf);

    sim->ents.ents = sim->ents_buf;
    sim->ents.cap  = PIRR_MAX_ENTITIES;
    sim->ents.n    = 0;
    /* Spawn on the macro layer (flat land near water); fallback to the
     * world origin if the scan finds nothing. */
    int sx = 0, sy = 0;
    (void)pirr_world_spawn(&sim->world, &sx, &sy);
    pirr_world_sync(&sim->world, sx, sy, 0);
    int id = rlk_entity_push(&sim->ents, sx, sy);
    assert(id == PIRR_PLAYER_ID);
}

int
pirr_sim_apply(pirr_sim_t *sim, pirr_action_t a) {
    assert(sim);

    if (a.kind == PIRR_ACT_NONE)
        return 0;   /* not a game action: no move, clock unchanged */

    sim->turn++;
    int moved = 1;
    if (a.kind == PIRR_ACT_MOVE) {
        moved = 0;
        rlk_entity_t *p = rlk_entity_get(&sim->ents, PIRR_PLAYER_ID);
        assert(p);
        const rlk_tile_t *t =
            pirr_world_tile(&sim->world, p->x + a.dx, p->y + a.dy);
        if (t && pirr_tile_enterable(t->type))
            moved = rlk_entity_move(&sim->world.tm, &sim->ents, PIRR_PLAYER_ID,
                                    a.dx, a.dy);
    } else {
        assert(a.kind == PIRR_ACT_WAIT);
    }
    /* Sync the window on the player and stamp the visit turn (cheap no-op
     * when the window does not move). */
    rlk_entity_t *p = rlk_entity_get(&sim->ents, PIRR_PLAYER_ID);
    assert(p);
    pirr_world_sync(&sim->world, p->x, p->y, sim->turn);
    return moved;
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
        h = rlk_hash_sub(h, (uint64_t)(uint32_t)sim->ents.ents[i].x);
        h = rlk_hash_sub(h, (uint64_t)(uint32_t)sim->ents.ents[i].y);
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
