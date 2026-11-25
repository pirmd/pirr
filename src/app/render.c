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

/* Shade level (0 = darkest .. PIRR_N_SHADES-1 = brightest) of a world
 * tile, derived from its continuous values: hillshading from the
 * altitude gradient (light from the NW) on land, depth ramp on water
 * (shore bright, deep dark). The level mapping is pirr_shade_level
 * (tiles.h), inverse of the factor baked into the atlas. */
static int
shade_level(pirr_sim_t *sim, int wx, int wy) {
    const pirr_tile_vals_t *v = pirr_world_vals(&sim->world, wx, wy);
    const rlk_tile_t *t = pirr_world_tile(&sim->world, wx, wy);
    if (!v || !t)
        return PIRR_N_SHADES / 2;
    float f;
    if (t->type == PIRR_TILE_WATER) {
        float depth = rlk_smoothstep_ramp(0.0f, PIRR_SEA_LEVEL_M, v->altitude);
        f = 1.15f - 0.50f * depth;
    } else {
        /* Lit when the terrain descends toward the SE (light from NW). */
        const pirr_tile_vals_t *e = pirr_world_vals(&sim->world, wx + 1, wy);
        const pirr_tile_vals_t *s = pirr_world_vals(&sim->world, wx, wy + 1);
        float ae = e ? e->altitude : v->altitude;
        float as = s ? s->altitude : v->altitude;
        float g = (v->altitude - ae) + (v->altitude - as);   /* m per tile */
        f = 1.0f + g * (6.0f / PIRR_ALT_SCALE_M);
    }
    return pirr_shade_level(f);
}

/* Filled diamond of radius r (Manhattan) centered on (cx, cy). */
static void
draw_diamond(pxl_canvas_t *cnv, int cx, int cy, int r) {
    for (int dy = -r; dy <= r; dy++) {
        int half = r - (dy < 0 ? -dy : dy);
        pxl_fill_rect(cnv, cx - half, cy + dy, 2 * half + 1, 1);
    }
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

    /* Only the visible screen rect is drawn (the scissor would clip the
     * rest anyway): PIRR_WIN_W/PIRR_TILE_PX by PIRR_WIN_H/PIRR_TILE_PX tiles
     * around the player, clamped to the loaded window. The camera is
     * world-aligned, so screen tile (0,0) is world tile (p->x - 20, ...). */
    const rlk_tilemap_t *tm = &sim->world.tm;
    const int vx0 = p->x - PIRR_WIN_W / (2 * PIRR_TILE_PX);
    const int vy0 = p->y - PIRR_WIN_H / (2 * PIRR_TILE_PX);
    const int vx1 = vx0 + PIRR_WIN_W / PIRR_TILE_PX;
    const int vy1 = vy0 + PIRR_WIN_H / PIRR_TILE_PX;
    const int wx0 = vx0 < tm->origin_x ? tm->origin_x : vx0;
    const int wy0 = vy0 < tm->origin_y ? tm->origin_y : vy0;
    const int wx1 = vx1 > tm->origin_x + tm->w ? tm->origin_x + tm->w : vx1;
    const int wy1 = vy1 > tm->origin_y + tm->h ? tm->origin_y + tm->h : vy1;
    for (int wy = wy0; wy < wy1; wy++) {
        for (int wx = wx0; wx < wx1; wx++) {
            const rlk_tile_t *t = pirr_world_tile(&sim->world, wx, wy);
            if (t) {
                pxl_draw_tile(cnv, &r->tiles.ts,
                              pirr_tile_index(t, shade_level(sim, wx, wy)),
                              wx * PIRR_TILE_PX, wy * PIRR_TILE_PX);
                if (t->flags & PIRR_TILE_FLAG_MARKED) {
                    /* posed marker: outlined diamond at tile center,
                     * so it reads on both light and dark ground */
                    int cx = wx * PIRR_TILE_PX + PIRR_TILE_PX / 2;
                    int cy = wy * PIRR_TILE_PX + PIRR_TILE_PX / 2;
                    pxl_canvas_set_color(cnv, pirr_palette[PAL_OUTLINE]);
                    draw_diamond(cnv, cx, cy, 4);
                    pxl_canvas_set_color(cnv, pirr_palette[PAL_ACCENT]);
                    draw_diamond(cnv, cx, cy, 3);
                }
            }
        }
    }

    /* Ground shadow (generated, never drawn into the sprite), then sprite. */
    pxl_canvas_set_color(cnv, pirr_palette[PAL_SHADOW]);
    pxl_fill_circle(cnv, p->x * PIRR_TILE_PX + PIRR_TILE_PX / 2,
                    p->y * PIRR_TILE_PX + PIRR_TILE_PX - 2, 4);
    pxl_draw_tile(cnv, &r->tiles.ts, PIRR_SPRITE_TILE,
                  p->x * PIRR_TILE_PX, p->y * PIRR_TILE_PX);

    /* Dev HUD: clock (J<day> HH:MM), seed, position, continuous values of
     * the player tile. */
    pxl_canvas_reset_camera(cnv);
    pxl_canvas_set_color(cnv, pirr_palette[PAL_HUD]);
    char buf[160];
    const pirr_tile_vals_t *v = pirr_world_vals(&sim->world, p->x, p->y);
    const uint64_t day = sim->turn / PIRR_SEC_PER_DAY + 1;
    const uint64_t rem = sim->turn % PIRR_SEC_PER_DAY;
    snprintf(buf, sizeof(buf), "J%llu %02llu:%02llu seed %llu pos %d,%d",
             (unsigned long long)day, (unsigned long long)(rem / 3600),
             (unsigned long long)((rem % 3600) / 60),
             (unsigned long long)sim->seed, p->x, p->y);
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
