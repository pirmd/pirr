#include <assert.h>

#include "replay.h"

int
pirr_cond_holds(pirr_replay_t *j, const pirr_cond_t *c) {
    assert(j && c);
    const pirr_entity_t *pl = &j->sim.ents.ents[PIRR_PLAYER_ID];
    switch (c->kind) {
    case PIRR_COND_DEAD:
        return pl->dead;
    case PIRR_COND_NEED_LT:
        return pl->needs.v[c->need] < c->thresh;
    case PIRR_COND_TILE_EQ: {
        const rlk_tile_t *t =
            pirr_world_tile(&j->sim.world, pl->base.x, pl->base.y);
        return t && t->kind == c->tile_kind;
    }
    case PIRR_COND_HASH_NE:
        return pirr_sim_hash(&j->sim) != c->hash;
    default:
        return 0;
    }
}

long
pirr_replay_first(pirr_replay_t *j, const pirr_cond_t *c) {
    assert(j && c);
    if (pirr_replay_seek(j, 0))
        return -1;
    if (pirr_cond_holds(j, c))
        return 0;
    const long hi0 = j->n;
    if (pirr_replay_seek(j, hi0))
        return -1;
    if (!pirr_cond_holds(j, c))
        return -1;   /* never true */
    long lo = 0, hi = hi0;
    while (hi - lo > 1) {
        const long mid = lo + (hi - lo) / 2;
        if (pirr_replay_seek(j, mid))
            return -1;
        if (pirr_cond_holds(j, c))
            hi = mid;
        else
            lo = mid;
    }
    (void)pirr_replay_seek(j, hi);
    return hi;
}
