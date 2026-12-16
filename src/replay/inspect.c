#include <assert.h>
#include <inttypes.h>
#include <stdio.h>

#include "replay.h"

static const char tile_char[PIRR_TILE_COUNT] = {
    '~', ':', '.', 'T', '#',
};

void
pirr_replay_dump(const pirr_replay_t *rp, FILE *out) {
    assert(rp && out);
    const pirr_entity_t *pl = &rp->sim.ents.ents[PIRR_PLAYER_ID];
    const rlk_tile_t *tp =
        pirr_world_tile(&rp->sim.world, pl->base.x, pl->base.y);
    assert(tp);   /* the window is always loaded on the player */
    fprintf(out, "pirr-dump v1\n");
    fprintf(out, "seed: %" PRIu64 "\n", rp->seed);
    fprintf(out, "step: %ld\n", rp->step);
    fprintf(out, "hash: %016" PRIx64 "\n", pirr_sim_hash(&rp->sim));
    fprintf(out, "turn: %" PRIu64 "\n", rp->sim.turn);
    fprintf(out, "player: %d %d\n", pl->base.x, pl->base.y);
    fprintf(out, "tile: %s\n",
            pirr_tile_kind_name((pirr_tile_kind_t)tp->kind));
    fprintf(out, "needs:");
    for (int k = 0; k < PIRR_NEED_COUNT; k++)
        fprintf(out, " %s %.2f", pirr_need_name((pirr_need_t)k),
                (double)pl->needs.v[k]);
    fprintf(out, "\n");
    fprintf(out, "wound: %s severity %u\n",
            pirr_wound_state_name(pl->wound.state),
            (unsigned)pl->wound.severity);
    fprintf(out, "inv: %u\n", (unsigned)pl->n_inv);
    for (int i = 0; i < pl->n_inv; i++)
        fprintf(out, "  %s mass %.2fkg nutrition %.2f\n",
                pirr_item_name(pl->inv[i].kind), (double)pl->inv[i].mass_kg,
                (double)pl->inv[i].nutrition);
    fprintf(out, "dead: %s\n",
            pl->dead ? pirr_death_cause_name(pl->dead_cause) : "no");
}

void
pirr_replay_map(const pirr_replay_t *rp, int r, FILE *out) {
    assert(rp && out && r >= 0);
    const pirr_entity_t *pl = &rp->sim.ents.ents[PIRR_PLAYER_ID];
    fprintf(out, "pirr-map v1 step %ld seed %" PRIu64 " center %d %d r %d\n",
            rp->step, rp->seed, pl->base.x, pl->base.y, r);
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            if (dx == 0 && dy == 0) {
                fputc('@', out);
                continue;
            }
            const rlk_tile_t t =
                pirr_world_tile_anywhere(&rp->sim.world, pl->base.x + dx,
                                    pl->base.y + dy);
            fputc(t.kind < PIRR_TILE_COUNT ? tile_char[t.kind] : '?', out);
        }
        fputc('\n', out);
    }
}
