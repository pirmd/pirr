#include <assert.h>
#include <stdio.h>

#include "pxl.h"

#include "palette.h"
#include "render.h"

/* Alert texts: one keyword per need, one message per tier entry. */
static const char *const need_word[PIRR_NEED_COUNT] =
    { "thirsty", "hungry", "cold", "tired" };
static const char *const need_msg[PIRR_NEED_COUNT][3] = {
    { "You are thirsty.", "You are very thirsty.", "You are parched." },
    { "You are hungry.", "You are very hungry.", "You are starving." },
    { "You are cold.", "You are very cold.", "You are freezing." },
    { "You are tired.", "You are exhausted.", "You can barely stand." },
};

/* Wound messages per severity (1..3), same ramp as the needs. */
static const char *const wound_msg[PIRR_WOUND_SEV_MAX] = {
    "You hurt yourself.", "Your wound bleeds.", "Your wound festers."
};

/* Message line per action result; NULL = the world shows the outcome. */
static const char *const result_msg[] = {
    [PIRR_RES_NONE]           = NULL,
    [PIRR_RES_MOVED]          = NULL,
    [PIRR_RES_MOVE_BLOCKED]   = "Blocked.",
    [PIRR_RES_WAIT]           = NULL,
    [PIRR_RES_PLACED]         = NULL,
    [PIRR_RES_DRUNK]          = "You drink.",
    [PIRR_RES_DRINK_BLOCKED]  = "No water nearby.",
    [PIRR_RES_TOOK]           = "You take what lies here.",
    [PIRR_RES_TAKE_BLOCKED]   = "Nothing to take here.",
    [PIRR_RES_CUT]            = "You cut branches.",
    [PIRR_RES_CUT_BLOCKED]    = "No forest here.",
    [PIRR_RES_ATE]            = "You eat.",
    [PIRR_RES_EAT_BLOCKED]    = "Nothing edible in your pack.",
    [PIRR_RES_RESTED]         = "You rest.",
    [PIRR_RES_SLEPT]          = "You sleep.",
    [PIRR_RES_CLEANED]        = "You clean your wound.",
    [PIRR_RES_CLEAN_BLOCKED]  = "Nothing to clean here.",
};

/* Help overlay lines; empty strings space the categories. */
static const char *const help_lines[] = {
    "actions",
    "  move    arrows hjkl yubn KP 7 9 1 3 (diag 3 s)",
    "  wait    space          marker  p",
    "  act     f: drink / cut / take",
    "  eat e   clean c        rest r    sleep s",
    "",
    "view",
    "  pack i  zoom +/-       fullscreen F11",
    "  dev HUD F2",
    "",
    "app",
    "  help ?  quit esc",
    "  on death: r replay seed, n next seed",
};

/* Hint verb for the contextual action, NULL when there is none. */
static const char *
context_verb(uint8_t kind) {
    switch (kind) {
    case PIRR_ACT_DRINK: return "drink";
    case PIRR_ACT_CUT:   return "cut";
    case PIRR_ACT_TAKE:  return "take";
    default:             return NULL;
    }
}

static const pxl_font_t *FONTS[] = { &pxl_font_ascii_8x8 };

/* 1 px outline offsets (4-neighborhood), scaled by z at zoom > 1. */
static const int8_t outline_d[4][2] = { {-1, 0}, {1, 0}, {0, -1}, {0, 1} };

#define BLINK_PERIOD_FRAMES 48u   /* P3 keyword blinks at half this rate */
#define MSG_REPEAT_FRAMES 120u    /* P2/P3 alert re-posted at this rate */

/* P3 alert blink: hidden on odd half-periods. */
static int
blink_hidden(unsigned frame) {
    return (frame / (BLINK_PERIOD_FRAMES / 2u)) % 2u == 1u;
}

/* Width of s at zoom z via the same writer/font as draw_str_z, so
 * centering always matches what is drawn. */
static int
text_w(const char *s, int z) {
    pxl_writer_t w;
    pxl_writer_init(&w, FONTS, 1);
    return pxl_text_bounds_transformed(&w, s, z).w;
}

/* Text at zoom z: the 4 outline passes, then the text pass. */
static void
draw_str_z(pxl_canvas_t *cnv, int x, int y, const char *s, int pal, int z) {
    pxl_writer_t w;
    pxl_writer_init(&w, FONTS, 1);
    for (int pass = 0; pass < 5; pass++) {
        const int outline = pass < 4;
        pxl_canvas_set_color(cnv, PIRR_PALETTE[outline ? PAL_OUTLINE : pal]);
        pxl_writer_set_cursor(&w, x + (outline ? outline_d[pass][0] * z : 0),
                                 y + (outline ? outline_d[pass][1] * z : 0));
        pxl_draw_text_transformed(cnv, &w, s, z, PXL_FLIP_NONE);
    }
}

/* Filled diamond of radius r (Manhattan) centered on (cx, cy), z px thick
 * per row at zoom z. */
static void
draw_diamond(pxl_canvas_t *cnv, int cx, int cy, int r, int z) {
    for (int dy = -r; dy <= r; dy++) {
        int half = r - (dy < 0 ? -dy : dy);
        pxl_fill_rect(cnv, cx - half * z, cy + dy * z, (2 * half + 1) * z, z);
    }
}

/* Shade level of a world tile: hillshading from the altitude gradient
 * (light from NW) on land, depth ramp on water. Inverse of the atlas
 * factor pirr_shade_factor (tiles.h). */
static int
shade_level(pirr_sim_t *sim, int wx, int wy, uint8_t kind) {
    /* Altitudes work inside and outside the loaded window (field probe),
     * so the hillshade is continuous across the window edge. */
    const float alt = pirr_world_alt_anywhere(&sim->world, wx, wy);
    float f;
    if (kind == PIRR_TILE_WATER) {
        float depth = rlk_smoothstep_ramp(0.0f, PIRR_SEA_LEVEL_M, alt);
        f = 1.15f - 0.50f * depth;
    } else {
        /* Lit when the terrain descends toward the SE (light from NW). */
        float ae = pirr_world_alt_anywhere(&sim->world, wx + 1, wy);
        float as = pirr_world_alt_anywhere(&sim->world, wx, wy + 1);
        float g = (alt - ae) + (alt - as);   /* m per tile */
        f = 1.0f + g * (6.0f / PIRR_ALT_SCALE_M);
    }
    return pirr_shade_level(f);
}

void
pirr_render_init(pirr_render_t *r, pirr_sim_t *sim) {
    assert(r && sim);
    pirr_tileset_init(&r->tiles, sim->seed);
    r->frame = 0;
    r->msg[0] = '\0';
    r->show_inv = 0;
    r->show_dev = 0;
    r->show_help = 0;
    r->zoom = 2;
    r->facing = 1;
    r->prev_seq = sim->result_seq;
    const pirr_entity_t *p = pirr_entity_get(&sim->ents, PIRR_PLAYER_ID);
    assert(p);
    for (int k = 0; k < PIRR_NEED_COUNT; k++)
        r->prev_tier[k] = pirr_need_tier(p->needs.v[k]);
    r->prev_wound = p->wound.severity;
}

/* Death screen: survival time, cause, seed, replay keys. */
static void
draw_death_screen(pirr_sim_t *sim, pxl_canvas_t *cnv,
                  const pirr_entity_t *p) {
    const int x = 48, y0 = cnv->pb->height / 2 - 28;
    char buf[96];
    draw_str_z(cnv, x, y0, "You are dead.", PAL_ACCENT, 1);
    const uint64_t day = sim->turn / PIRR_SEC_PER_DAY + 1;
    const uint64_t rem = sim->turn % PIRR_SEC_PER_DAY;
    snprintf(buf, sizeof buf, "Survived: J%llu %02llu:%02llu",
             (unsigned long long)day, (unsigned long long)(rem / 3600),
             (unsigned long long)((rem % 3600) / 60));
    draw_str_z(cnv, x, y0 + 14, buf, PAL_HUD, 1);
    snprintf(buf, sizeof buf, "Cause: %s",
             pirr_death_cause_name(p->dead_cause));
    draw_str_z(cnv, x, y0 + 28, buf, PAL_HUD, 1);
    snprintf(buf, sizeof buf, "Seed: %llu", (unsigned long long)sim->seed);
    draw_str_z(cnv, x, y0 + 42, buf, PAL_HUD, 1);
    draw_str_z(cnv, x, y0 + 68, "[r] retry  [n] new seed  [esc] quit",
               PAL_HUD, 1);
}

/* Terrain: one extra tile on each side covers the W%16/H%16 remainder
 * at any window size (the scissor clips the overflow). Tiles past the
 * loaded window are evaluated on the spot, so a wider screen shows real
 * terrain with no seam when the window slides. Camera must already
 * be set. */
static void
draw_terrain(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv,
             pirr_entity_t *p, int z) {
    const int W = cnv->pb->width, H = cnv->pb->height, TS = PIRR_TILE_PX * z;
    const int vx0 = p->base.x - W / (2 * TS) - 1;
    const int vy0 = p->base.y - H / (2 * TS) - 1;
    const int vx1 = vx0 + W / TS + 2;
    const int vy1 = vy0 + H / TS + 2;
    for (int wy = vy0; wy < vy1; wy++) {
        for (int wx = vx0; wx < vx1; wx++) {
            const rlk_tile_t t = pirr_world_tile_anywhere(&sim->world, wx, wy);
            pxl_draw_tile_transformed(cnv, &r->tiles.ts,
                        pirr_tile_index(&t, shade_level(sim, wx, wy, t.kind)),
                        wx * TS, wy * TS, z, PXL_FLIP_NONE);
            if (t.flags & PIRR_TILE_FLAG_MARKED) {
                /* posed marker: outlined diamond at tile center,
                 * so it reads on both light and dark ground */
                int cx = wx * TS + TS / 2;
                int cy = wy * TS + TS / 2;
                pxl_canvas_set_color(cnv, PIRR_PALETTE[PAL_OUTLINE]);
                draw_diamond(cnv, cx, cy, 4, z);
                pxl_canvas_set_color(cnv, PIRR_PALETTE[PAL_ACCENT]);
                draw_diamond(cnv, cx, cy, 3, z);
            }
        }
    }
}

/* Shadow then sprite for every living entity. Camera must already
 * be set. */
static void
draw_entities(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv, int z) {
    const int TS = PIRR_TILE_PX * z;
    for (int i = 0; i < sim->ents.n; i++) {
        const pirr_entity_t *e = &sim->ents.ents[i];
        if (e->dead)
            continue;
        pxl_canvas_set_color(cnv, PIRR_PALETTE[PAL_SHADOW]);
        pxl_fill_circle(cnv, e->base.x * TS + TS / 2,
                        e->base.y * TS + TS - 2 * z, 4 * z);
        pxl_draw_sprite_transformed(cnv, &r->tiles.ts, &r->tiles.sprite, 0,
                                    e->base.x * TS, e->base.y * TS, z,
                                    i == PIRR_PLAYER_ID && r->facing < 0
                                        ? PXL_FLIP_H : PXL_FLIP_NONE);
    }
}

/* Dev HUD (F2): raw debug numbers, hidden by default.
 * Screen coordinates. */
static void
draw_dev_hud(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv,
             pirr_entity_t *p, int z) {
    if (!r->show_dev)
        return;
    char buf[160];
    const pirr_tile_vals_t *v = pirr_world_vals(&sim->world, p->base.x,
                                                p->base.y);
    const uint64_t day = sim->turn / PIRR_SEC_PER_DAY + 1;
    const uint64_t rem = sim->turn % PIRR_SEC_PER_DAY;
    snprintf(buf, sizeof(buf), "J%llu %02llu:%02llu seed %llu pos %d,%d",
             (unsigned long long)day, (unsigned long long)(rem / 3600),
             (unsigned long long)((rem % 3600) / 60),
             (unsigned long long)sim->seed, p->base.x, p->base.y);
    draw_str_z(cnv, 4 * z, 4 * z, buf, PAL_HUD, z);
    if (v) {
        snprintf(buf, sizeof(buf),
                 "alt %.0fm hum %.2f tmp %.1fC fert %.2f cov %.2f",
                 (double)v->altitude, (double)v->humidity,
                 (double)v->temperature, (double)v->fertility,
                 (double)v->cover);
        draw_str_z(cnv, 4 * z, 14 * z, buf, PAL_HUD, z);
    }
    snprintf(buf, sizeof(buf),
             "thi %.2f hun %.2f wrn %.2f fat %.2f wnd %d%s%s",
             (double)p->needs.v[PIRR_NEED_THIRST],
             (double)p->needs.v[PIRR_NEED_HUNGER],
             (double)p->needs.v[PIRR_NEED_WARMTH],
             (double)p->needs.v[PIRR_NEED_FATIGUE], p->wound.severity,
             p->wound.state == PIRR_WOUND_FRESH ? "d" : "",
             p->wound.state == PIRR_WOUND_INFECTED ? "i" : "");
    draw_str_z(cnv, 4 * z, 24 * z, buf, PAL_HUD, z);
}

/* Message line update: an action result wins, then a need or wound tier
 * entry, then the periodic re-post of the top alert. */
static void
post_msg(pirr_render_t *r, pirr_sim_t *sim, pirr_entity_t *p) {
    int msg_set = 0;
    if (sim->result_seq != r->prev_seq) {
        r->prev_seq = sim->result_seq;
        const char *m = result_msg[sim->last_result];
        if (m) {
            snprintf(r->msg, sizeof(r->msg), "%s", m);
            msg_set = 1;
        }
    }
    for (int k = 0; k < PIRR_NEED_COUNT; k++) {
        const int tier = pirr_need_tier(p->needs.v[k]);
        if (!msg_set && tier > r->prev_tier[k] && tier >= 1)
            snprintf(r->msg, sizeof(r->msg), "%s", need_msg[k][tier - 1]);
        r->prev_tier[k] = tier;
    }
    /* The wound follows the same ramp: severity 1..3 = tiers P1..P3. */
    const int wtier = p->wound.severity;
    if (!msg_set && wtier > r->prev_wound && wtier >= 1)
        snprintf(r->msg, sizeof(r->msg), "%s", wound_msg[wtier - 1]);
    r->prev_wound = wtier;
    if (!msg_set && (r->frame % MSG_REPEAT_FRAMES) == 0u) {
        int top = p->wound.severity, topk = -1;
        for (int k = 0; k < PIRR_NEED_COUNT; k++) {
            const int t = pirr_need_tier(p->needs.v[k]);
            if (t > top) {
                top = t;
                topk = k;
            }
        }
        if (top >= 2)
            snprintf(r->msg, sizeof(r->msg), "%s",
                     topk >= 0 ? need_msg[topk][top - 1] : wound_msg[top - 1]);
    }
}

/* Need and wound keywords above the sprite from tier P2 up, P3 blinking.
 * Screen coordinates. */
static void
draw_alerts(pirr_render_t *r, pxl_canvas_t *cnv,
            const pirr_entity_t *p, int z) {
    r->frame++;
    const int W = cnv->pb->width, H = cnv->pb->height, TS = PIRR_TILE_PX * z;
    int kw = 0;
    for (int k = 0; k < PIRR_NEED_COUNT; k++) {
        const int tier = pirr_need_tier(p->needs.v[k]);
        if (tier >= 2 && !(tier >= 3 && blink_hidden(r->frame))) {
            draw_str_z(cnv, W / 2 - text_w(need_word[k], z) / 2,
                       H / 2 - TS - 10 * z - kw * 10 * z, need_word[k],
                       tier >= 3 ? PAL_ACCENT : PAL_HUD, z);
            kw++;
        }
    }
    const int wtier = p->wound.severity;
    if (wtier >= 2 &&
        !(wtier >= PIRR_WOUND_SEV_MAX && blink_hidden(r->frame))) {
        const char *wword = p->wound.state == PIRR_WOUND_INFECTED
                          ? "infected" : "wounded";
        draw_str_z(cnv, W / 2 - text_w(wword, z) / 2,
                   H / 2 - TS - 10 * z - kw * 10 * z, wword,
                   wtier >= PIRR_WOUND_SEV_MAX ? PAL_ACCENT : PAL_HUD, z);
    }
}

/* Contextual [f] hint under the sprite, hidden when there is nothing
 * to do. Screen coordinates. */
static void
draw_hint(pirr_sim_t *sim, pxl_canvas_t *cnv, int z) {
    const char *verb =
        context_verb(pirr_context_action(sim, PIRR_PLAYER_ID).kind);
    if (!verb)
        return;
    const int W = cnv->pb->width, H = cnv->pb->height, TS = PIRR_TILE_PX * z;
    char buf[32];
    snprintf(buf, sizeof(buf), "[f] %s", verb);
    draw_str_z(cnv, W / 2 - text_w(buf, z) / 2,
               H / 2 + TS / 2 + 2 * z, buf, PAL_ACCENT, z);
}

/* Screen coordinates. */
static void
draw_msg_line(const pirr_render_t *r, pxl_canvas_t *cnv, int z) {
    if (r->msg[0])
        draw_str_z(cnv, 4 * z, cnv->pb->height - 12 * z, r->msg, PAL_HUD, z);
}

/* Pack panel on toggle (i): carried items and mass. Screen coordinates. */
static void
draw_pack(const pirr_render_t *r, pirr_entity_t *p, pxl_canvas_t *cnv, int z) {
    if (!r->show_inv)
        return;
    char buf[64];
    int counts[PIRR_ITEM_COUNT] = {0};
    for (int i = 0; i < p->n_inv; i++)
        counts[p->inv[i].kind]++;
    const int x = cnv->pb->width - 132 * z;
    int y = 4 * z;
    for (int k = 0; k < PIRR_ITEM_COUNT; k++)
        if (counts[k] > 0) {
            snprintf(buf, sizeof(buf), "%s x%d",
                     pirr_item_name((pirr_item_kind_t)k), counts[k]);
            draw_str_z(cnv, x, y, buf, PAL_HUD, z);
            y += 10 * z;
        }
    snprintf(buf, sizeof(buf), "%.1f / %.0f kg",
             (double)pirr_entity_mass(p), (double)PIRR_CARRY_LIMIT_KG);
    draw_str_z(cnv, x, y, buf, PAL_HUD, z);
}

/* Help modal (?): opaque panel (pxl has no alpha), text zoom shrinks to
 * fit the window. Screen coordinates. */
static void
draw_help_overlay(pxl_canvas_t *cnv) {
    const int W = cnv->pb->width, H = cnv->pb->height;
    const int n = (int)(sizeof help_lines / sizeof *help_lines);
    const char *const title = "~ keys ~";
    int w = text_w(title, 1);
    for (int i = 0; i < n; i++) {
        const int lw = text_w(help_lines[i], 1);
        if (lw > w)
            w = lw;
    }
    int hz = 2;   /* mini font zoom for the modal */
    while (hz > 1 && (w * hz + 24 > W || (n + 2) * 10 * hz + 12 > H))
        hz--;
    const int pw = w * hz + 24, ph = (n + 2) * 10 * hz + 12;
    const int px = W / 2 - pw / 2, py = H / 2 - ph / 2;
    pxl_canvas_set_color(cnv, PIRR_PALETTE[PAL_OUTLINE]);
    pxl_fill_rect(cnv, px, py, pw, ph);
    pxl_canvas_set_color(cnv, PIRR_PALETTE[PAL_ACCENT]);
    pxl_fill_rect(cnv, px, py, pw, 2);
    pxl_fill_rect(cnv, px, py + ph - 2, pw, 2);
    pxl_fill_rect(cnv, px, py, 2, ph);
    pxl_fill_rect(cnv, px + pw - 2, py, 2, ph);
    draw_str_z(cnv, px + (pw - text_w(title, hz)) / 2,
               py + 6 * hz, title, PAL_ACCENT, hz);
    for (int i = 0; i < n; i++) {
        const char *l = help_lines[i];
        if (!*l)
            continue;   /* spacing between categories */
        draw_str_z(cnv, px + 12, py + (16 + i * 10) * hz, l,
                   l[0] == ' ' ? PAL_HUD : PAL_ACCENT, hz);
    }
}

void
pirr_render_draw(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv) {
    assert(r && sim && cnv);

    pirr_entity_t *p = pirr_entity_get(&sim->ents, PIRR_PLAYER_ID);
    assert(p);

    /* Dead player: the death screen replaces the world. */
    if (p->dead) {
        draw_death_screen(sim, cnv, p);
        return;
    }

    /* Layout follows the actual canvas size: the window is resizable.
     * Zoom z scales tiles, sprite and text together. */
    const int W = cnv->pb->width, H = cnv->pb->height;
    const int z = r->zoom < PIRR_ZOOM_MIN ? PIRR_ZOOM_MIN
                : (r->zoom > PIRR_ZOOM_MAX ? PIRR_ZOOM_MAX : r->zoom);
    const int TS = PIRR_TILE_PX * z;   /* tile size on screen */

    /* Camera: player at screen center. */
    pxl_canvas_set_offset(cnv,
                          W / 2 - p->base.x * TS - TS / 2,
                          H / 2 - p->base.y * TS - TS / 2);

    draw_terrain(r, sim, cnv, p, z);

    draw_entities(r, sim, cnv, z);

    pxl_canvas_reset_offset(cnv);
    draw_dev_hud(r, sim, cnv, p, z);

    draw_alerts(r, cnv, p, z);
    post_msg(r, sim, p);
    draw_hint(sim, cnv, z);
    draw_msg_line(r, cnv, z);

    draw_pack(r, p, cnv, z);

    if (r->show_help)
        draw_help_overlay(cnv);
}
