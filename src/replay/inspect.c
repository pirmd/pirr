#include <assert.h>
#include <inttypes.h>
#include <stdio.h>

#include "replay.h"

static const char tile_char[PIRR_TILE_COUNT] = {
    '~', ':', '.', 'T', '#',
};

void
pirr_replay_dump(pirr_replay_t *j, FILE *out) {
    assert(j && out);
    const pirr_entity_t *pl = &j->sim.ents.ents[PIRR_PLAYER_ID];
    const rlk_tile_t *tp = pirr_world_tile(&j->sim.world, pl->base.x, pl->base.y);
    fprintf(out, "pirr-dump v1\n");
    fprintf(out, "seed: %" PRIu64 "\n", j->seed);
    fprintf(out, "step: %ld\n", j->pos);
    fprintf(out, "hash: %016" PRIx64 "\n", pirr_sim_hash(&j->sim));
    fprintf(out, "turn: %" PRIu64 "\n", j->sim.turn);
    fprintf(out, "player: %d %d\n", pl->base.x, pl->base.y);
    fprintf(out, "tile: %s\n",
            tp ? pirr_tile_type_name((pirr_tile_type_t)tp->type) : "?");
    fprintf(out, "needs:");
    for (int k = 0; k < PIRR_NEED_COUNT; k++)
        fprintf(out, " %s %.2f", pirr_need_name(k), (double)pl->needs.v[k]);
    fprintf(out, "\n");
    fprintf(out, "wound: severity %u dirty %u infected %u\n",
            (unsigned)pl->wound.severity, (unsigned)pl->wound.dirty,
            (unsigned)pl->wound.infected);
    fprintf(out, "inv: %u\n", (unsigned)pl->inv_n);
    for (int i = 0; i < pl->inv_n; i++)
        fprintf(out, "  %s mass %.2fkg nutrition %.2f\n",
                pirr_item_name(pl->inv[i].kind), (double)pl->inv[i].mass_kg,
                (double)pl->inv[i].nutrition);
    fprintf(out, "dead: %s\n",
            pl->dead ? pirr_death_cause_name(pl->dead_cause) : "no");
}

void
pirr_replay_map(pirr_replay_t *j, int r, FILE *out) {
    assert(j && out && r >= 0);
    const pirr_entity_t *pl = &j->sim.ents.ents[PIRR_PLAYER_ID];
    fprintf(out, "pirr-map v1 step %ld seed %" PRIu64 " center %d %d r %d\n",
            j->pos, j->seed, pl->base.x, pl->base.y, r);
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            if (dx == 0 && dy == 0) {
                fputc('@', out);
                continue;
            }
            const rlk_tile_t t =
                pirr_world_tile_anywhere(&j->sim.world, pl->base.x + dx,
                                    pl->base.y + dy);
            fputc(t.type < PIRR_TILE_COUNT ? tile_char[t.type] : '?', out);
        }
        fputc('\n', out);
    }
}
