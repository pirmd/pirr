#include <assert.h>
#include <stdio.h>

#include "pxl.h"

#include "palette.h"
#include "render.h"

void
pirr_render_init(pirr_render_t *r, const pirr_sim_t *sim) {
    assert(r && sim);
    pirr_palette_init();
    pirr_tileset_build(&r->tiles, sim->seed);
}

void
pirr_render_draw(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv) {
    assert(r && sim && cnv);

    rlk_entity_t *p = rlk_entity_get(&sim->ents, PIRR_PLAYER_ID);
    assert(p);

    /* Camera: player at screen center, tile-aligned scroll. */
    pxl_canvas_set_camera(cnv,
                          PIRR_WIN_W / 2 - p->x * PIRR_TILE_PX - PIRR_TILE_PX / 2,
                          PIRR_WIN_H / 2 - p->y * PIRR_TILE_PX - PIRR_TILE_PX / 2);

    /* Tile grid (scissor clips what is off-screen). */
    for (int wy = 0; wy < PIRR_WORLD_H; wy++) {
        for (int wx = 0; wx < PIRR_WORLD_W; wx++) {
            const rlk_tile_t *t = pirr_world_tile(&sim->world, wx, wy);
            pxl_draw_tile(cnv, &r->tiles.ts, pirr_tile_index(t),
                          wx * PIRR_TILE_PX, wy * PIRR_TILE_PX);
        }
    }

    /* Ground shadow (generated, never drawn into the sprite), then sprite. */
    pxl_canvas_set_color(cnv, pirr_palette[PAL_SHADOW]);
    pxl_fill_circle(cnv, p->x * PIRR_TILE_PX + PIRR_TILE_PX / 2,
                    p->y * PIRR_TILE_PX + PIRR_TILE_PX - 2, 4);
    pxl_draw_tile(cnv, &r->tiles.ts, PIRR_SPRITE_TILE,
                  p->x * PIRR_TILE_PX, p->y * PIRR_TILE_PX);

    /* Dev HUD: seed, clock, position, continuous values of the player tile. */
    pxl_canvas_reset_camera(cnv);
    pxl_canvas_set_color(cnv, pirr_palette[PAL_HUD]);
    char buf[160];
    const pirr_tile_vals_t *v = pirr_world_vals(&sim->world, p->x, p->y);
    snprintf(buf, sizeof(buf), "seed %llu turn %llu pos %d,%d",
             (unsigned long long)sim->seed, (unsigned long long)sim->turn,
             p->x, p->y);
    pxl_draw_str(cnv, 4, 4, buf);
    if (v) {
        snprintf(buf, sizeof(buf),
                 "alt %.0fm hum %.2f tmp %.1fC fert %.2f cov %.2f",
                 (double)v->altitude, (double)v->humidity,
                 (double)v->temperature, (double)v->fertility,
                 (double)v->cover);
        pxl_draw_str(cnv, 4, 14, buf);
    }
}
