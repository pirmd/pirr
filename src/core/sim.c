#include <assert.h>
#include <string.h>

#include "rlk.h"

#include "sim.h"

void
pirr_sim_init(pirr_sim_t *sim, uint64_t seed,
              rlk_tile_t *tile_buf, pirr_tile_vals_t *vals_buf) {
    assert(sim && tile_buf && vals_buf);

    *sim = (pirr_sim_t){0};
    sim->seed = seed;
    sim->turn = 0;
    pirr_world_init(&sim->world, seed, tile_buf, vals_buf);

    sim->ents.ents = sim->ents_buf;
    sim->ents.cap  = PIRR_MAX_ENTITIES;
    sim->ents.n    = 0;
    int id = rlk_entity_push(&sim->ents, PIRR_WORLD_W / 2, PIRR_WORLD_H / 2);
    assert(id == PIRR_PLAYER_ID);
}

int
pirr_sim_apply(pirr_sim_t *sim, pirr_action_t a) {
    assert(sim);

    if (a.kind == PIRR_ACT_NONE)
        return 0;   /* not a game action: no move, clock unchanged */

    int moved = 1;
    if (a.kind == PIRR_ACT_MOVE) {
        moved = rlk_entity_move(&sim->world.tm, &sim->ents, PIRR_PLAYER_ID,
                                a.dx, a.dy);
    } else {
        assert(a.kind == PIRR_ACT_WAIT);
    }
    sim->turn++;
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

    const rlk_tile_t *t = sim->world.tm.tiles;
    for (int i = 0; i < PIRR_WORLD_W * PIRR_WORLD_H; i++) {
        h = rlk_hash_sub(h, t[i].type);
        h = rlk_hash_sub(h, t[i].flags);
        h = rlk_hash_sub(h, t[i].biome);
        h = rlk_hash_sub(h, t[i].variant);
        h = rlk_hash_sub(h, t[i].depth);
    }

    const pirr_tile_vals_t *v = sim->world.vals;
    for (int i = 0; i < PIRR_WORLD_W * PIRR_WORLD_H; i++) {
        h = fold_f32(h, v[i].altitude);
        h = fold_f32(h, v[i].humidity);
        h = fold_f32(h, v[i].temperature);
        h = fold_f32(h, v[i].fertility);
        h = fold_f32(h, v[i].cover);
    }
    return h;
}
