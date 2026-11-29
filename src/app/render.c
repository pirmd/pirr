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

/* Death screen cause labels. */
static const char *const death_en[PIRR_DEATH_COUNT] = {
    "", "cold", "thirst", "hunger", "exhaustion", "wound"
};

/* Message line text per action result (sober, short, no exclamation).
 * NULL = no message: the world itself shows the outcome (sprite moved,
 * marker posed, clock advanced). */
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

/* Short verb of the contextual [f] action, for the hint under the sprite. */
static const char *
context_verb(uint8_t kind) {
    switch (kind) {
    case PIRR_ACT_DRINK: return "drink";
    case PIRR_ACT_CUT:   return "cut";
    case PIRR_ACT_TAKE:  return "take";
    default:             return NULL;
    }
}

/* 1 px outline offsets (4-neighborhood), scaled by z at zoom > 1. */
static const int8_t outline_d[4][2] = { {-1, 0}, {1, 0}, {0, -1}, {0, 1} };

/* Text over the map gets a 1 px dark edge (four shifted copies) so it stays
 * readable on light tiles -- an outline, not a backdrop: the map stays bare
 * in windowed and fullscreen mode alike. */
static void
draw_str_outline(pxl_canvas_t *cnv, int x, int y, const char *s, int pal) {
    pxl_canvas_set_color(cnv, pirr_palette[PAL_OUTLINE]);
    for (int k = 0; k < 4; k++)
        pxl_draw_str(cnv, x + outline_d[k][0], y + outline_d[k][1], s);
    pxl_canvas_set_color(cnv, pirr_palette[pal]);
    pxl_draw_str(cnv, x, y, s);
}

#define BLINK_PERIOD_FRAMES 48u   /* P3 keyword blinks at half this rate */
#define MSG_REPEAT_FRAMES 120u    /* P2/P3 alert re-posted at this rate */

/* P3 alert blink: hidden on odd half-periods. */
static int
blink_hidden(unsigned frame) {
    return (frame / (BLINK_PERIOD_FRAMES / 2u)) % 2u == 1u;
}

/* Help overlay (?) lines: category headers (accent) and key lines
 * (indented, HUD color), empty strings as spacing between categories. */
static const char *const help_lines[] = {
    "actions",
    "  move    arrows hjkl yubn KP1-9 (diag 3 s)",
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

void
pirr_render_init(pirr_render_t *r, pirr_sim_t *sim) {
    assert(r && sim);
    pirr_palette_init();
    pirr_tileset_build(&r->tiles, sim->seed);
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

/* Death screen: survival time, cause, seed, and the replay keys. Calm,
 * three lines of record plus the key hint. */
static void
draw_death_screen(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv,
                  const pirr_entity_t *p) {
    (void)r;
    pxl_canvas_reset_camera(cnv);
    const int x = 48, y0 = cnv->pb->height / 2 - 28;
    char buf[96];
    draw_str_outline(cnv, x, y0, "You are dead.", PAL_ACCENT);
    const uint64_t day = sim->turn / PIRR_SEC_PER_DAY + 1;
    const uint64_t rem = sim->turn % PIRR_SEC_PER_DAY;
    snprintf(buf, sizeof buf, "Survived: J%llu %02llu:%02llu",
             (unsigned long long)day, (unsigned long long)(rem / 3600),
             (unsigned long long)((rem % 3600) / 60));
    draw_str_outline(cnv, x, y0 + 14, buf, PAL_HUD);
    snprintf(buf, sizeof buf, "Cause: %s",
             death_en[p->dead_cause < PIRR_DEATH_COUNT ? p->dead_cause : 0]);
    draw_str_outline(cnv, x, y0 + 28, buf, PAL_HUD);
    snprintf(buf, sizeof buf, "Seed: %llu", (unsigned long long)sim->seed);
    draw_str_outline(cnv, x, y0 + 42, buf, PAL_HUD);
    draw_str_outline(cnv, x, y0 + 68, "[r] retry  [n] new seed  [esc] quit",
                     PAL_HUD);
}

/* Shade level (0 darkest .. PIRR_N_SHADES-1 brightest) of a world tile:
 * hillshading from the altitude gradient (light from NW) on land, depth
 * ramp on water (shore bright, deep dark). Inverse of the atlas factor:
 * pirr_shade_level (tiles.h). */
static int
shade_level(pirr_sim_t *sim, int wx, int wy, uint8_t type) {
    /* Altitudes work inside and outside the loaded window (field probe),
     * so the hillshade is continuous across the window edge. */
    const float alt = pirr_world_alt_any(&sim->world, wx, wy);
    float f;
    if (type == PIRR_TILE_WATER) {
        float depth = rlk_smoothstep_ramp(0.0f, PIRR_SEA_LEVEL_M, alt);
        f = 1.15f - 0.50f * depth;
    } else {
        /* Lit when the terrain descends toward the SE (light from NW). */
        float ae = pirr_world_alt_any(&sim->world, wx + 1, wy);
        float as = pirr_world_alt_any(&sim->world, wx, wy + 1);
        float g = (alt - ae) + (alt - as);   /* m per tile */
        f = 1.0f + g * (6.0f / PIRR_ALT_SCALE_M);
    }
    return pirr_shade_level(f);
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

/* The sprite is drawn pixel by pixel from the atlas, skipping the
 * transparent cells (0): pxl_draw_tile is a raw blit and would stamp those
 * zero pixels (black) over the ground. App-side until pxl grows an
 * alpha-aware blit (inter-version BILAN). Each source pixel becomes a
 * z x z block at zoom z. */
static void
draw_sprite(pxl_canvas_t *cnv, const pirr_tileset_t *t, int x, int y, int z,
            int flip) {
    const int col = PIRR_SPRITE_TILE % t->ts.cols;
    const int row = PIRR_SPRITE_TILE / t->ts.cols;
    for (int py = 0; py < PIRR_TILE_PX; py++)
        for (int px = 0; px < PIRR_TILE_PX; px++) {
            const int sx = flip ? PIRR_TILE_PX - 1 - px : px;
            const pxl_t c = t->atlas.data[(row * PIRR_TILE_PX + py) *
                                          t->atlas.stride +
                                          col * PIRR_TILE_PX + sx];
            if (c == 0)
                continue;
            pxl_canvas_set_color(cnv, c);
            pxl_fill_rect(cnv, x + px * z, y + py * z, z, z);
        }
}

/* Tile at zoom z: plain pxl_draw_tile at 1x, nearest-neighbor scaled blit
 * from the atlas above (camera offset applies to the scaled destination). */
static void
draw_tile_z(pxl_canvas_t *cnv, const pirr_tileset_t *t, int idx, int x, int y,
            int z) {
    if (z <= 1) {
        pxl_draw_tile(cnv, &t->ts, idx, x, y);
        return;
    }
    const int col = idx % t->ts.cols, row = idx / t->ts.cols;
    const pxl_rect_t src = { col * PIRR_TILE_PX, row * PIRR_TILE_PX,
                             PIRR_TILE_PX, PIRR_TILE_PX };
    pxl_blit_transformed(cnv, &t->atlas, src, x, y, z, PXL_FLIP_NONE);
}

/* Text at zoom z: each glyph is rendered at 1x into a scratch cell, then
 * stamped as z x z blocks, skipping empty pixels (no black behind text).
 * The dark outline is stamped first, offset by z; z == 1 falls back to
 * draw_str_outline. */
static void
draw_str_z(pxl_canvas_t *cnv, int x, int y, const char *s, int pal, int z) {
    if (z <= 1) {
        draw_str_outline(cnv, x, y, s, pal);
        return;
    }
    static pxl_t cell[8 * 8];
    const int adv = pxl_str_bounds("M").w;   /* 1x advance, scaled below */
    for (int pass = 0; pass < 5; pass++) {
        const int cpal = pass < 4 ? PAL_OUTLINE : pal;
        const int ox = x + (pass < 4 ? outline_d[pass][0] * z : 0);
        const int oy = y + (pass < 4 ? outline_d[pass][1] * z : 0);
        int cx = ox;
        for (const char *p = s; *p; p++) {
            pxl_buf_t gb = { .data = cell, .width = 8, .height = 8,
                             .stride = 8 };
            pxl_canvas_t gc;
            pxl_canvas_init(&gc, &gb);
            memset(cell, 0, sizeof cell);
            pxl_canvas_set_color(&gc, pirr_palette[cpal]);
            pxl_draw_char(&gc, 0, 0, (unsigned char)*p);
            for (int gy = 0; gy < 8; gy++)
                for (int gx = 0; gx < 8; gx++)
                    if (cell[gy * 8 + gx] != 0) {
                        pxl_canvas_set_color(cnv, pirr_palette[cpal]);
                        pxl_fill_rect(cnv, cx + gx * z, oy + gy * z, z, z);
                    }
            cx += adv * z;
        }
    }
}

/* Terrain: one extra tile column/row on each side so the whole canvas is
 * covered at any window size (the scissor clips the extra tiles; the
 * W%16/H%16 remainder would otherwise leave a black band). Beyond the
 * loaded window, tiles are evaluated on the spot (pure worldgen +
 * diffs): the world is continuous, so a screen wider than the window
 * (fullscreen) shows real terrain -- no band, no stretch, no seam jump
 * when the window slides. Camera must already be set. */
static void
draw_terrain(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv,
             pirr_entity_t *p, int W, int H, int z, int TS) {
    const int vx0 = p->base.x - W / (2 * TS) - 1;
    const int vy0 = p->base.y - H / (2 * TS) - 1;
    const int vx1 = vx0 + W / TS + 2;
    const int vy1 = vy0 + H / TS + 2;
    for (int wy = vy0; wy < vy1; wy++) {
        for (int wx = vx0; wx < vx1; wx++) {
            const rlk_tile_t t = pirr_world_tile_any(&sim->world, wx, wy);
            draw_tile_z(cnv, &r->tiles,
                        pirr_tile_index(&t, shade_level(sim, wx, wy, t.type)),
                        wx * TS, wy * TS, z);
            if (t.flags & PIRR_TILE_FLAG_MARKED) {
                /* posed marker: outlined diamond at tile center,
                 * so it reads on both light and dark ground */
                int cx = wx * TS + TS / 2;
                int cy = wy * TS + TS / 2;
                pxl_canvas_set_color(cnv, pirr_palette[PAL_OUTLINE]);
                draw_diamond(cnv, cx, cy, 4, z);
                pxl_canvas_set_color(cnv, pirr_palette[PAL_ACCENT]);
                draw_diamond(cnv, cx, cy, 3, z);
            }
        }
    }
}

/* Ground shadow (generated, never drawn into the sprite), then the
 * sprite of every living entity -- the player is entity 0, the loop
 * is the NPC-ready path (phases 4-5), already exercised with a second
 * entity in the debug tests. Camera must already be set. */
static void
draw_entities(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv,
              int z, int TS) {
    for (int i = 0; i < sim->ents.n; i++) {
        const pirr_entity_t *e = &sim->ents.ents[i];
        if (e->dead)
            continue;
        pxl_canvas_set_color(cnv, pirr_palette[PAL_SHADOW]);
        pxl_fill_circle(cnv, e->base.x * TS + TS / 2,
                        e->base.y * TS + TS - 2 * z, 4 * z);
        draw_sprite(cnv, &r->tiles, e->base.x * TS, e->base.y * TS, z,
                    i == PIRR_PLAYER_ID && r->facing < 0);
    }
}

/* Dev HUD behind the F2 toggle: clock J<day> HH:MM, seed, pos, tile
 * values, numeric needs -- hidden by default, the clock included. The
 * player-facing time comes later from an in-world means (a watch) or
 * the light of day/night (phase 2), not from a permanent overlay.
 * Screen coordinates (camera reset by the caller). */
static void
draw_dev_hud(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv,
             pirr_entity_t *p, int z) {
    char buf[160];
    if (r->show_dev) {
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
                 p->wound.dirty ? "d" : "", p->wound.infected ? "i" : "");
        draw_str_z(cnv, 4 * z, 24 * z, buf, PAL_HUD, z);
    }
}

/* Need keywords above the sprite from tier P2 up, centered on it;
 * P3 blinks (the only visual alert of the game). A tier entry posts
 * the message line, unless an action result was posted this frame
 * (it wins). At P2/P3 the message line insists: re-post the top alert
 * every MSG_REPEAT_FRAMES frames. Screen coordinates. */
static void
draw_need_alerts(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv,
                 pirr_entity_t *p, int W, int H, int z, int TS) {
    r->frame++;
    int kw = 0;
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
        if (tier >= 2 && !(tier >= 3 && blink_hidden(r->frame))) {
            draw_str_z(cnv, W / 2 - pxl_str_bounds(need_word[k]).w * z / 2,
                       H / 2 - TS - 10 * z - kw * 10 * z, need_word[k],
                       tier >= 3 ? PAL_ACCENT : PAL_HUD, z);
            kw++;
        }
    }
    /* The wound follows the same ramp: severity 1..3 = tiers P1..P3. */
    const int wtier = p->wound.severity;
    if (!msg_set && wtier > r->prev_wound && wtier >= 1)
        snprintf(r->msg, sizeof r->msg, "%s", wound_msg[wtier - 1]);
    r->prev_wound = wtier;
    if (wtier >= 2 && !(wtier >= 3 && blink_hidden(r->frame))) {
        const char *wword = p->wound.infected ? "infected" : "wounded";
        draw_str_z(cnv, W / 2 - pxl_str_bounds(wword).w * z / 2,
                   H / 2 - TS - 10 * z - kw * 10 * z, wword,
                   wtier >= 3 ? PAL_ACCENT : PAL_HUD, z);
        kw++;
    }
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

/* Contextual [f] hint under the sprite, centered on it, accent color;
 * hidden when the context offers nothing (pure render, no sim change). */
static void
draw_hint(pirr_sim_t *sim, pxl_canvas_t *cnv, int W, int H, int z, int TS) {
    const char *verb =
        context_verb(pirr_context_action(sim, PIRR_PLAYER_ID).kind);
    if (verb) {
        char buf[32];
        snprintf(buf, sizeof(buf), "[f] %s", verb);
        draw_str_z(cnv, W / 2 - pxl_str_bounds(buf).w * z / 2,
                   H / 2 + TS / 2 + 2 * z, buf, PAL_ACCENT, z);
    }
}

/* The message line, bottom left. Screen coordinates. */
static void
draw_msg_line(const pirr_render_t *r, pxl_canvas_t *cnv, int H, int z) {
    if (r->msg[0])
        draw_str_z(cnv, 4 * z, H - 12 * z, r->msg, PAL_HUD, z);
}

/* Pack panel, top right, on toggle: one line per item kind carried,
 * then the mass over the carry limit. Free to look at. */
static void
draw_pack(const pirr_render_t *r, pirr_entity_t *p, pxl_canvas_t *cnv,
          int W, int z) {
    if (r->show_inv) {
        char buf[64];
        int counts[PIRR_ITEM_COUNT] = {0};
        for (int i = 0; i < p->inv_n; i++)
            counts[p->inv[i].kind]++;
        const int x = W - 132 * z;
        int y = 4 * z;
        for (int k = 0; k < PIRR_ITEM_COUNT; k++)
            if (counts[k] > 0) {
                snprintf(buf, sizeof(buf), "%s x%d", pirr_item_name((uint8_t)k),
                         counts[k]);
                draw_str_z(cnv, x, y, buf, PAL_HUD, z);
                y += 10 * z;
            }
        snprintf(buf, sizeof(buf), "%.1f / %.0f kg",
                 (double)pirr_entity_mass(p), (double)PIRR_CARRY_LIMIT_KG);
        draw_str_z(cnv, x, y, buf, PAL_HUD, z);
    }
}

/* Transient help overlay (?): an opaque dark panel centered on screen
 * (pxl has no alpha; a solid panel is the readable convention for a
 * modal), accent border, centered title, lines in HUD color. The text
 * uses a mini font zoom (2x when it fits the window, less otherwise).
 * Screen coordinates. */
static void
draw_help_overlay(pxl_canvas_t *cnv, int W, int H) {
    const int n = (int)(sizeof help_lines / sizeof *help_lines);
    const char *const title = "~ keys ~";
    int w = pxl_str_bounds(title).w;
    for (int i = 0; i < n; i++) {
        const int lw = pxl_str_bounds(help_lines[i]).w;
        if (lw > w)
            w = lw;
    }
    int hz = 2;   /* mini font zoom for the modal */
    while (hz > 1 && (w * hz + 24 > W || (n + 2) * 10 * hz + 12 > H))
        hz--;
    const int pw = w * hz + 24, ph = (n + 2) * 10 * hz + 12;
    const int px = W / 2 - pw / 2, py = H / 2 - ph / 2;
    pxl_canvas_set_color(cnv, pirr_palette[PAL_OUTLINE]);
    pxl_fill_rect(cnv, px, py, pw, ph);
    pxl_canvas_set_color(cnv, pirr_palette[PAL_ACCENT]);
    pxl_fill_rect(cnv, px, py, pw, 2);
    pxl_fill_rect(cnv, px, py + ph - 2, pw, 2);
    pxl_fill_rect(cnv, px, py, 2, ph);
    pxl_fill_rect(cnv, px + pw - 2, py, 2, ph);
    draw_str_z(cnv, px + (pw - pxl_str_bounds(title).w * hz) / 2,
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
        draw_death_screen(r, sim, cnv, p);
        return;
    }

    /* The layout follows the actual canvas size: the window may be resized
     * (--width/--height, fullscreen on F11) and the backend buffer changes
     * with it. Zoom z scales tiles, sprite and text together (base tile
     * stays 16 px); the camera keeps the player at screen center. */
    const int W = cnv->pb->width, H = cnv->pb->height;
    const int z = r->zoom < 1 ? 1 : (r->zoom > 4 ? 4 : r->zoom);
    const int TS = PIRR_TILE_PX * z;   /* tile size on screen */

    /* Camera: player at screen center, tile-aligned scroll. */
    pxl_canvas_set_camera(cnv,
                          W / 2 - p->base.x * TS - TS / 2,
                          H / 2 - p->base.y * TS - TS / 2);

    draw_terrain(r, sim, cnv, p, W, H, z, TS);

    draw_entities(r, sim, cnv, z, TS);

    pxl_canvas_reset_camera(cnv);
    draw_dev_hud(r, sim, cnv, p, z);

    draw_need_alerts(r, sim, cnv, p, W, H, z, TS);
    draw_hint(sim, cnv, W, H, z, TS);
    draw_msg_line(r, cnv, H, z);

    draw_pack(r, p, cnv, W, z);

    if (r->show_help)
        draw_help_overlay(cnv, W, H);
}
