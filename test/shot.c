#include <assert.h>
#include <stdio.h>

#include "shot.h"

/* Deterministic debug palette, RGB per tile kind. */
static const unsigned char pal[PIRR_TILE_COUNT][3] = {
    {  40,  90, 200 },   /* water */
    { 210, 200, 150 },   /* sand */
    {  70, 160,  70 },   /* grass */
    {  25, 110,  45 },   /* forest */
    { 130, 130, 130 },   /* rock */
};

void
pirr_replay_shot(const pirr_replay_t *rp, int r, FILE *out) {
    assert(rp && out && r >= 0);
    const int side = (2 * r + 1) * PIRR_SHOT_SCALE;
    const pirr_entity_t *pl = &rp->sim.ents.ents[PIRR_PLAYER_ID];
    fprintf(out, "P6\n%d %d\n255\n", side, side);
    for (int py = 0; py < side; py++) {
        for (int px = 0; px < side; px++) {
            const int tx = pl->base.x - r + px / PIRR_SHOT_SCALE;
            const int ty = pl->base.y - r + py / PIRR_SHOT_SCALE;
            unsigned char rgb[3];
            if (tx == pl->base.x && ty == pl->base.y) {
                rgb[0] = 230; rgb[1] = 40; rgb[2] = 40;   /* player: red */
            } else {
                const rlk_tile_t t =
                    pirr_world_tile_anywhere(&rp->sim.world, tx, ty);
                if (t.kind < PIRR_TILE_COUNT)
                    for (int c = 0; c < 3; c++)
                        rgb[c] = pal[t.kind][c];
                else
                    rgb[0] = rgb[1] = rgb[2] = 0;
                if ((t.flags & PIRR_TILE_FLAG_MARKED) &&
                    px % PIRR_SHOT_SCALE == 0 && py % PIRR_SHOT_SCALE == 0) {
                    rgb[0] = rgb[1] = rgb[2] = 255;       /* marker corner */
                }
                for (int e = 0; e < rp->sim.ents.n; e++) {
                    const pirr_entity_t *en = &rp->sim.ents.ents[e];
                    if (en != pl && en->base.x == tx && en->base.y == ty) {
                        rgb[0] = 230; rgb[1] = 230; rgb[2] = 60;  /* yellow */
                    }
                }
            }
            fwrite(rgb, 1, 3, out);
        }
    }
}
