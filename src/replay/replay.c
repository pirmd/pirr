#include <assert.h>
#include <string.h>

#include "replay.h"

void
pirr_replay_init(pirr_replay_t *rp, const pirr_action_log_t *log,
                 uint64_t seed) {
    assert(rp && log && log->actions);
    memset(rp, 0, sizeof *rp);
    rp->actions = log->actions;
    rp->n = (long)log->n;
    rp->seed = seed;
    pirr_sim_init(&rp->sim, seed, &rp->wbuf);
}

long
pirr_replay_step(pirr_replay_t *rp) {
    assert(rp);
    if (rp->step < rp->n) {
        pirr_sim_step(&rp->sim, rp->actions[rp->step]);
        rp->step++;
    }
    return rp->step;
}

uint64_t
pirr_replay_hash(const pirr_replay_t *rp) {
    assert(rp);
    return pirr_sim_hash(&rp->sim);
}

/* Does cond hold at the current state? */
static int
cond_holds(const pirr_replay_t *rp, const pirr_cond_t *c) {
    assert(rp && c);
    const pirr_entity_t *pl = &rp->sim.ents.ents[PIRR_PLAYER_ID];
    switch (c->kind) {
    case PIRR_COND_DEAD:
        return pl->dead;
    case PIRR_COND_NEED_LT:
        return pl->needs.v[c->need] < c->thresh;
    case PIRR_COND_TILE_EQ: {
        const rlk_tile_t *t =
            pirr_world_tile(&rp->sim.world, pl->base.x, pl->base.y);
        assert(t);   /* the window is always loaded on the player */
        return t->kind == c->tile_kind;
    }
    default:
        return 0;
    }
}

long
pirr_replay_first(pirr_replay_t *rp, const pirr_cond_t *c) {
    assert(rp && c);
    pirr_sim_init(&rp->sim, rp->seed, &rp->wbuf);
    rp->step = 0;
    while (rp->step < rp->n && !cond_holds(rp, c))
        pirr_replay_step(rp);
    return cond_holds(rp, c) ? rp->step : -1;
}

