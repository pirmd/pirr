#include <assert.h>
#include <stdio.h>

#include "pxl.h"

#include "palette.h"
#include "render.h"

/* One keyword per need, drawn near the player from tier P2 up; the message
 * line text per need and tier (P1..P3) on tier entry. */
static const char *const need_word[PIRR_NEED_COUNT] =
    { "thirsty", "hungry", "cold", "tired" };
static const char *const need_msg[PIRR_NEED_COUNT][3] = {
    { "You are thirsty.", "You are very thirsty.", "You are parched." },
    { "You are hungry.", "You are very hungry.", "You are starving." },
    { "You are cold.", "You are very cold.", "You are freezing." },
    { "You are tired.", "You are exhausted.", "You can barely stand." },
};

/* Wound messages per severity (1..3), same ramp as the needs. */
static const char *const wound_msg[3] = {
    "You hurt yourself.", "Your wound bleeds.", "Your wound festers."
};

/* Death screen cause labels (French UI, ASCII only). */
static const char *const death_fr[PIRR_DEATH_COUNT] = {
    "", "froid", "soif", "faim", "epuisement", "blessure"
};

#define BLINK_PERIOD_FRAMES 48u   /* P3 keyword blinks at half this rate */

void
pirr_render_init(pirr_render_t *r, pirr_sim_t *sim) {
    assert(r && sim);
    pirr_palette_init();
    pirr_tileset_build(&r->tiles, sim->seed);
    r->frame = 0;
    r->msg[0] = '\0';
    r->show_inv = 0;
    const pirr_entity_t *p = pirr_entity_get(&sim->ents, PIRR_PLAYER_ID);
    assert(p);
    for (int k = 0; k < PIRR_NEED_COUNT; k++)
        r->prev_tier[k] = pirr_need_tier(p->needs.v[k]);
    r->prev_wound = p->wound.severity;
}

/* Death screen: survival time, cause, seed, and the replay keys. Calm,
 * three lines of record plus the key hint. */
static void
draw_death_screen(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv,
                  const pirr_entity_t *p) {
    (void)r;
    pxl_canvas_reset_camera(cnv);
    const int x = 48, y0 = PIRR_WIN_H / 2 - 28;
    char buf[96];
    pxl_canvas_set_color(cnv, pirr_palette[PAL_ACCENT]);
    pxl_draw_str(cnv, x, y0, "Tu es mort.");
    pxl_canvas_set_color(cnv, pirr_palette[PAL_HUD]);
    const uint64_t day = sim->turn / PIRR_SEC_PER_DAY + 1;
    const uint64_t rem = sim->turn % PIRR_SEC_PER_DAY;
    snprintf(buf, sizeof buf, "Survie : J%llu %02llu:%02llu",
             (unsigned long long)day, (unsigned long long)(rem / 3600),
             (unsigned long long)((rem % 3600) / 60));
    pxl_draw_str(cnv, x, y0 + 14, buf);
    snprintf(buf, sizeof buf, "Cause : %s",
             death_fr[p->dead_cause < PIRR_DEATH_COUNT ? p->dead_cause : 0]);
    pxl_draw_str(cnv, x, y0 + 28, buf);
    snprintf(buf, sizeof buf, "Graine : %llu", (unsigned long long)sim->seed);
    pxl_draw_str(cnv, x, y0 + 42, buf);
    pxl_draw_str(cnv, x, y0 + 68, "[r] rejouer  [n] nouvelle graine  [esc] quitter");
}

/* Shade level (0 darkest .. PIRR_N_SHADES-1 brightest) of a world tile:
 * hillshading from the altitude gradient (light from NW) on land, depth
 * ramp on water (shore bright, deep dark). Inverse of the atlas factor:
 * pirr_shade_level (tiles.h). */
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

    pirr_entity_t *p = pirr_entity_get(&sim->ents, PIRR_PLAYER_ID);
    assert(p);

    /* Dead player: the death screen replaces the world. */
    if (p->dead) {
        draw_death_screen(r, sim, cnv, p);
        return;
    }

    /* Camera: player at screen center, tile-aligned scroll. */
    pxl_canvas_set_camera(cnv,
                          PIRR_WIN_W / 2 - p->base.x * PIRR_TILE_PX
                              - PIRR_TILE_PX / 2,
                          PIRR_WIN_H / 2 - p->base.y * PIRR_TILE_PX
                              - PIRR_TILE_PX / 2);

    /* Only the visible screen rect is drawn (the scissor would clip the
     * rest anyway): PIRR_WIN_W/PIRR_TILE_PX by PIRR_WIN_H/PIRR_TILE_PX tiles
     * around the player, clamped to the loaded window. The camera is
     * world-aligned, so screen tile (0,0) is world tile (p->x - 20, ...). */
    const rlk_tilemap_t *tm = &sim->world.tm;
    const int vx0 = p->base.x - PIRR_WIN_W / (2 * PIRR_TILE_PX);
    const int vy0 = p->base.y - PIRR_WIN_H / (2 * PIRR_TILE_PX);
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
    pxl_fill_circle(cnv, p->base.x * PIRR_TILE_PX + PIRR_TILE_PX / 2,
                    p->base.y * PIRR_TILE_PX + PIRR_TILE_PX - 2, 4);
    pxl_draw_tile(cnv, &r->tiles.ts, PIRR_SPRITE_TILE,
                  p->base.x * PIRR_TILE_PX, p->base.y * PIRR_TILE_PX);

    /* Dev HUD: clock J<day> HH:MM, seed, pos, tile values, numeric needs. */
    pxl_canvas_reset_camera(cnv);
    pxl_canvas_set_color(cnv, pirr_palette[PAL_HUD]);
    char buf[160];
    const pirr_tile_vals_t *v = pirr_world_vals(&sim->world, p->base.x,
                                                p->base.y);
    const uint64_t day = sim->turn / PIRR_SEC_PER_DAY + 1;
    const uint64_t rem = sim->turn % PIRR_SEC_PER_DAY;
    snprintf(buf, sizeof(buf), "J%llu %02llu:%02llu seed %llu pos %d,%d",
             (unsigned long long)day, (unsigned long long)(rem / 3600),
             (unsigned long long)((rem % 3600) / 60),
             (unsigned long long)sim->seed, p->base.x, p->base.y);
    pxl_draw_str(cnv, 4, 4, buf);
    if (v) {
        snprintf(buf, sizeof(buf),
                 "alt %.0fm hum %.2f tmp %.1fC fert %.2f cov %.2f",
                 (double)v->altitude, (double)v->humidity,
                 (double)v->temperature, (double)v->fertility,
                 (double)v->cover);
        pxl_draw_str(cnv, 4, 14, buf);
    }
    snprintf(buf, sizeof(buf), "thi %.2f hun %.2f wrn %.2f fat %.2f wnd %d%s%s",
             (double)p->needs.v[PIRR_NEED_THIRST],
             (double)p->needs.v[PIRR_NEED_HUNGER],
             (double)p->needs.v[PIRR_NEED_WARMTH],
             (double)p->needs.v[PIRR_NEED_FATIGUE], p->wound.severity,
             p->wound.dirty ? "d" : "", p->wound.infected ? "i" : "");
    pxl_draw_str(cnv, 4, 24, buf);

    /* Need keywords above the sprite from tier P2 up; P3 blinks (the only
     * visual alert of the game). A tier entry posts the message line. */
    r->frame++;
    int kw = 0;
    for (int k = 0; k < PIRR_NEED_COUNT; k++) {
        const int tier = pirr_need_tier(p->needs.v[k]);
        if (tier > r->prev_tier[k] && tier >= 1)
            snprintf(r->msg, sizeof(r->msg), "%s", need_msg[k][tier - 1]);
        r->prev_tier[k] = tier;
        if (tier >= 2 &&
            !(tier >= 3 && (r->frame / (BLINK_PERIOD_FRAMES / 2u)) % 2u == 1u)) {
            pxl_canvas_set_color(cnv, tier >= 3 ? pirr_palette[PAL_ACCENT]
                                                : pirr_palette[PAL_HUD]);
            pxl_draw_str(cnv, PIRR_WIN_W / 2 - 24,
                         PIRR_WIN_H / 2 - PIRR_TILE_PX - 10 - kw * 10,
                         need_word[k]);
            kw++;
        }
    }
    /* The wound follows the same ramp: severity 1..3 = tiers P1..P3. */
    const int wtier = p->wound.severity;
    if (wtier > r->prev_wound && wtier >= 1)
        snprintf(r->msg, sizeof r->msg, "%s", wound_msg[wtier - 1]);
    r->prev_wound = wtier;
    if (wtier >= 2 &&
        !(wtier >= 3 && (r->frame / (BLINK_PERIOD_FRAMES / 2u)) % 2u == 1u)) {
        pxl_canvas_set_color(cnv, wtier >= 3 ? pirr_palette[PAL_ACCENT]
                                            : pirr_palette[PAL_HUD]);
        pxl_draw_str(cnv, PIRR_WIN_W / 2 - 24,
                     PIRR_WIN_H / 2 - PIRR_TILE_PX - 10 - kw * 10,
                     p->wound.infected ? "infected" : "wounded");
        kw++;
    }
    if (r->msg[0]) {
        pxl_canvas_set_color(cnv, pirr_palette[PAL_HUD]);
        pxl_draw_str(cnv, 4, PIRR_WIN_H - 12, r->msg);
    }

    /* Pack panel, top right, on toggle: one line per item kind carried,
     * then the mass over the carry limit. Free to look at. */
    if (r->show_inv) {
        int counts[PIRR_ITEM_COUNT] = {0};
        for (int i = 0; i < p->inv_n; i++)
            counts[p->inv[i].kind]++;
        const int x = PIRR_WIN_W - 132;
        int y = 4;
        pxl_canvas_set_color(cnv, pirr_palette[PAL_HUD]);
        for (int k = 0; k < PIRR_ITEM_COUNT; k++)
            if (counts[k] > 0) {
                snprintf(buf, sizeof(buf), "%s x%d", pirr_item_name((uint8_t)k),
                         counts[k]);
                pxl_draw_str(cnv, x, y, buf);
                y += 10;
            }
        snprintf(buf, sizeof(buf), "%.1f / %.0f kg",
                 (double)pirr_entity_mass(p), (double)PIRR_CARRY_LIMIT_KG);
        pxl_draw_str(cnv, x, y, buf);
    }
}
