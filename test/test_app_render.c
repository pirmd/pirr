/* App-layer render tests, headless: offscreen pxl canvas over a plain
 * pixel buffer -- no window, no display. Links tiles.c + render.c + libpxl. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pxl.h"

#include "pirr.h"
#include "palette.h"
#include "render.h"
#include "tiles.h"

#define MOVE(dx_, dy_) ((pirr_action_t){ .kind = PIRR_ACT_MOVE, \
                                          .dx = (int8_t)(dx_), .dy = (int8_t)(dy_) })

static pirr_world_buffers_t wbuf;

static pxl_t fb[PIRR_WIN_W * PIRR_WIN_H];

static void
draw_frame(pirr_render_t *r, pirr_sim_t *s) {
    static pxl_buf_t buf;
    buf = (pxl_buf_t){ .data = fb, .width = PIRR_WIN_W, .height = PIRR_WIN_H,
                       .stride = PIRR_WIN_W };
    pxl_canvas_t cnv;
    pxl_canvas_init(&cnv, &buf);
    memset(fb, 0, sizeof(fb));
    pirr_render_draw(r, s, &cnv);
}

static void
test_render_offscreen(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &wbuf);
    static pirr_render_t r;
    pirr_render_init(&r, &s);

    /* init builds the tileset for the sim's seed */
    static pirr_tileset_t t2;
    pirr_tileset_build(&t2, s.seed);
    assert(memcmp(r.tiles.pixels, t2.pixels, sizeof(t2.pixels)) == 0);

    draw_frame(&r, &s);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    /* camera centers the player: the sprite's cloth pixel lands at the
     * screen center (sprite grid row 8, col 8 = 'C') */
    assert(fb[PIRR_WIN_H / 2 * PIRR_WIN_W + PIRR_WIN_W / 2] ==
           pirr_palette[PAL_CLOTH]);
    /* the sprite is drawn alpha-aware: its transparent corner cell
     * (grid 0,0 = '.') leaves the ground visible, no black box */
    assert(fb[(PIRR_WIN_H / 2 - 8) * PIRR_WIN_W + (PIRR_WIN_W / 2 - 8)] != 0);

    /* facing flip (app-side state, not in the sim): sprite grid (5,8) is
     * the right eye 'E'; with facing = -1 the blit mirrors the source
     * column and the same screen pixel shows skin (grid 5,7 = 'S') */
    const int z = r.zoom;
    const int ex = PIRR_WIN_W / 2 - PIRR_TILE_PX * z / 2 + 8 * z;
    const int ey = PIRR_WIN_H / 2 - PIRR_TILE_PX * z / 2 + 5 * z;
    assert(fb[ey * PIRR_WIN_W + ex] == pirr_palette[PAL_EYE]);
    r.facing = -1;
    draw_frame(&r, &s);
    assert(fb[ey * PIRR_WIN_W + ex] == pirr_palette[PAL_SKIN]);
    r.facing = 1;
    draw_frame(&r, &s);
    assert(fb[ey * PIRR_WIN_W + ex] == pirr_palette[PAL_EYE]);
}

/* The posed marker is an outlined accent diamond on the tile: draw one,
 * step off the tile, and read the pixels back. */
static void
test_render_marker(void) {
    static const pirr_action_t dirs[4] = {
        MOVE(1, 0), MOVE(0, 1), MOVE(-1, 0), MOVE(0, -1)
    };
    for (uint64_t seed = 1; seed <= 64; seed++) {
        pirr_sim_t s;
        pirr_sim_init(&s, seed, &wbuf);
        pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
        assert(p);
        int ox = p->base.x, oy = p->base.y;
        assert(pirr_sim_apply(&s, PIRR_ACTION_PLACE) == 0);
        const rlk_tile_t *t = pirr_world_tile(&s.world, ox, oy);
        assert(t && (t->flags & PIRR_TILE_FLAG_MARKED));

        int moved = 0;
        for (int d = 0; d < 4 && !moved; d++) {
            int x0 = p->base.x, y0 = p->base.y;
            pirr_sim_apply(&s, dirs[d]);
            moved = (p->base.x != x0 || p->base.y != y0);
        }
        if (!moved)
            continue;   /* no walkable neighbor at spawn: next seed */

        static pirr_render_t r;
        pirr_render_init(&r, &s);
        r.zoom = 1;   /* marker geometry is asserted at 1x */
        draw_frame(&r, &s);

        /* marked tile center, in screen coords: screen = world + offset,
         * and the camera offset centers the player tile on screen */
        int mx = PIRR_WIN_W / 2 + (ox - p->base.x) * PIRR_TILE_PX;
        int my = PIRR_WIN_H / 2 + (oy - p->base.y) * PIRR_TILE_PX;
        assert(mx >= 0 && mx + 4 < PIRR_WIN_W && my >= 0 && my < PIRR_WIN_H);
        assert(fb[my * PIRR_WIN_W + mx] == pirr_palette[PAL_ACCENT]);
        assert(fb[my * PIRR_WIN_W + mx + 4] == pirr_palette[PAL_OUTLINE]);
        assert(fb[my * PIRR_WIN_W + mx + 5] != pirr_palette[PAL_OUTLINE]);
        return;
    }
    assert(0);   /* no seed in 1..64 with a walkable spawn neighbor */
}

/* Death screen: a dead player gets the 3-line record (title in accent
 * color, cause + seed lines) instead of the world. */
static void
test_render_death_screen(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &wbuf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    p->dead = 1;
    p->dead_cause = PIRR_DEATH_THIRST;
    static pirr_render_t r;
    pirr_render_init(&r, &s);
    draw_frame(&r, &s);
    /* the title band (y = H/2-28, 8 px tall, x from 48) holds accent
     * pixels of "You are dead." */
    const int y0 = PIRR_WIN_H / 2 - 28;
    int accent = 0;
    for (int y = y0; y < y0 + 8 && !accent; y++)
        for (int x = 48; x < 48 + 8 * 10; x++)
            if (fb[y * PIRR_WIN_W + x] == pirr_palette[PAL_ACCENT]) {
                accent = 1;
                break;
            }
    assert(accent);
    /* the world is not drawn: the sprite's cloth pixel at screen center
     * is background, not PAL_CLOTH */
    assert(fb[PIRR_WIN_H / 2 * PIRR_WIN_W + PIRR_WIN_W / 2] !=
           pirr_palette[PAL_CLOTH]);
}

/* The layout follows the actual canvas size, not the PIRR_WIN_W/H default
 * (window resized via --width/--height or fullscreen): drawing into a
 * smaller buffer still centers the player on that buffer. */
static void
test_render_follows_canvas_size(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &wbuf);
    static pirr_render_t r;
    pirr_render_init(&r, &s);

    enum { W = 640, H = 480 };
    static pxl_t small[W * H];
    pxl_buf_t buf = { .data = small, .width = W, .height = H, .stride = W };
    pxl_canvas_t cnv;
    pxl_canvas_init(&cnv, &buf);
    memset(small, 0, sizeof(small));
    pirr_render_draw(&r, &s, &cnv);
    assert(small[H / 2 * W + W / 2] == pirr_palette[PAL_CLOTH]);
}

/* Odd canvas size (as in fullscreen on a non-multiple-of-16 resolution):
 * the tile field must cover the whole canvas -- no uncovered band on any
 * edge -- while the player stays centered. */
static void
test_render_covers_odd_canvas(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &wbuf);
    static pirr_render_t r;
    pirr_render_init(&r, &s);

    enum { W = 650, H = 470 };   /* 650 % 16 = 10, 470 % 16 = 6 */
    static pxl_t odd[W * H];
    pxl_buf_t buf = { .data = odd, .width = W, .height = H, .stride = W };
    pxl_canvas_t cnv;
    pxl_canvas_init(&cnv, &buf);
    memset(odd, 0, sizeof(odd));
    pirr_render_draw(&r, &s, &cnv);
    assert(odd[0] != 0);                       /* top-left corner */
    assert(odd[W - 1] != 0);                   /* top-right */
    assert(odd[(H - 1) * W] != 0);             /* bottom-left */
    assert(odd[H * W - 1] != 0);               /* bottom-right */
    assert(odd[H / 2 * W + W / 2] == pirr_palette[PAL_CLOTH]);
}

/* Screen larger than the loaded 96x96 window (fullscreen): the lookup is
 * clamped to the window, so every pixel stays covered no matter where the
 * camera stands inside the window -- no band, no variability. Walk the
 * player across a chunk boundary (window slides) and re-check. */
static void
test_render_covers_screen_larger_than_window(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &wbuf);
    static pirr_render_t r;
    pirr_render_init(&r, &s);

    enum { W = 2000, H = 1600 };   /* > 96*16 = 1536 px window edge */
    static pxl_t big[W * H];
    pxl_buf_t buf = { .data = big, .width = W, .height = H, .stride = W };
    pxl_canvas_t cnv;

    /* Slide the loaded window around the player: the screen position of
     * the window edge varies, the coverage must not. */
    const pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    for (int d = -64; d <= 64; d += 16) {
        pirr_world_sync(&s.world, p->base.x + d, p->base.y + d, 0);
        pxl_canvas_init(&cnv, &buf);
        memset(big, 0, sizeof(big));
        pirr_render_draw(&r, &s, &cnv);
        assert(big[0] != 0);
        assert(big[W - 1] != 0);
        assert(big[(H - 1) * W] != 0);
        assert(big[H * W - 1] != 0);
        assert(big[H / 2 * W + W / 2] == pirr_palette[PAL_CLOTH]);
    }
}

/* The message line carries the action result, posted once per applied
 * action: a drink attempt posts its outcome, the next frame without a new
 * action does not repost, and a wait (no message) leaves the line alone. */
static void
test_render_action_message(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &wbuf);
    static pirr_render_t r;
    pirr_render_init(&r, &s);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    const int water = pirr_tile_water_adjacent(&s.world, p->base.x, p->base.y);

    pirr_sim_apply(&s, PIRR_ACTION_DRINK);
    assert(s.last_result == (water ? PIRR_RES_DRUNK : PIRR_RES_DRINK_BLOCKED));
    draw_frame(&r, &s);
    assert(strcmp(r.msg, water ? "You drink." : "No water nearby.") == 0);

    /* posted once: the next frame without a new action keeps the line */
    r.msg[0] = '\0';
    draw_frame(&r, &s);
    assert(r.msg[0] == '\0');

    /* wait has no message of its own */
    pirr_sim_apply(&s, PIRR_ACTION_WAIT);
    assert(s.last_result == PIRR_RES_WAIT);
    draw_frame(&r, &s);
    assert(r.msg[0] == '\0');
}

/* The dev HUD (clock included) is hidden by default: with show_dev off the
 * top-left block is pure terrain, and toggling back off restores the exact
 * same pixels -- the clock is not a special case. Toggling on adds the
 * HUD-colored lines over the same terrain (no sim action between frames, so
 * any new HUD pixel comes from the dev text). Text over the map carries a
 * dark outline -- checked on the death screen, where the buffer was cleared
 * to 0 and the world is not drawn, so outline pixels there can only come
 * from the text edge. */
static void
test_render_dev_hud_toggle_and_outline(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &wbuf);
    static pirr_render_t r;
    pirr_render_init(&r, &s);
    assert(r.show_dev == 0);

    /* top-left block where the dev HUD lines live */
    enum { X1 = 320, Y1 = 34 };
    static pxl_t blk_off[X1 * Y1];
    int hud_off = 0;
    draw_frame(&r, &s);
    for (int y = 0; y < Y1; y++)
        for (int x = 0; x < X1; x++) {
            pxl_t c = fb[y * PIRR_WIN_W + x];
            blk_off[y * X1 + x] = c;
            if (c == pirr_palette[PAL_HUD])
                hud_off++;
        }

    r.show_dev = 1;
    int hud_on = 0;
    draw_frame(&r, &s);
    for (int y = 0; y < Y1; y++)
        for (int x = 0; x < X1; x++)
            if (fb[y * PIRR_WIN_W + x] == pirr_palette[PAL_HUD])
                hud_on++;
    assert(hud_on > hud_off);   /* dev lines add HUD-colored text */

    r.show_dev = 0;
    draw_frame(&r, &s);
    for (int y = 0; y < Y1; y++)
        for (int x = 0; x < X1; x++)
            assert(fb[y * PIRR_WIN_W + x] == blk_off[y * X1 + x]);

    /* outline: death screen over a cleared buffer, title band */
    pirr_sim_t s2;
    pirr_sim_init(&s2, 42, &wbuf);
    pirr_entity_t *p2 = pirr_entity_get(&s2.ents, PIRR_PLAYER_ID);
    assert(p2);
    p2->dead = 1;
    p2->dead_cause = PIRR_DEATH_THIRST;
    static pirr_render_t r2;
    pirr_render_init(&r2, &s2);
    draw_frame(&r2, &s2);
    const int y0 = PIRR_WIN_H / 2 - 28;
    int outline = 0;
    for (int y = y0 - 2; y < y0 + 10; y++)
        for (int x = 46; x < 48 + 9 * 14; x++)
            if (fb[y * PIRR_WIN_W + x] == pirr_palette[PAL_OUTLINE])
                outline++;
    assert(outline > 20);   /* "You are dead." has a dark edge */
}

/* While a need sits at P2/P3, the message line insists: the top alert is
 * re-posted every MSG_REPEAT_FRAMES frames, not only on tier entry. An
 * action result on the repeat frame still wins. */
static void
test_render_message_repeat(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &wbuf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    static pirr_render_t r;
    pirr_render_init(&r, &s);
    p->needs.v[PIRR_NEED_THIRST] = 0.05f;   /* tier 3 */

    draw_frame(&r, &s);                     /* tier entry posts */
    assert(strcmp(r.msg, "You are parched.") == 0);

    /* not re-posted on an arbitrary frame */
    r.msg[0] = '\0';
    draw_frame(&r, &s);
    assert(r.msg[0] == '\0');

    /* re-posted when the repeat interval elapses (frame % 120 == 0) */
    int draws = 0;
    do {
        r.msg[0] = '\0';
        draw_frame(&r, &s);
        draws++;
    } while (r.msg[0] == '\0' && draws < 200);
    assert(draws > 1);                      /* not every frame */
    assert(strcmp(r.msg, "You are parched.") == 0);

    /* an action result on the repeat frame wins over the repeat */
    while ((r.frame % 120u) != 119u)
        draw_frame(&r, &s);
    const int water = pirr_tile_water_adjacent(&s.world, p->base.x, p->base.y);
    pirr_sim_apply(&s, PIRR_ACTION_DRINK);
    draw_frame(&r, &s);                     /* frame % 120 == 0 */
    assert(strcmp(r.msg, water ? "You drink." : "No water nearby.") == 0);
}

/* The help overlay (?) is a modal dark panel over the map: toggled on, the
 * central block gains panel (PAL_OUTLINE) and text (PAL_HUD) pixels over the
 * same terrain; toggled back off, the block is pixel-identical to the first
 * frame. */
static void
test_render_help_overlay(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &wbuf);
    static pirr_render_t r;
    pirr_render_init(&r, &s);
    assert(r.show_help == 0);

    enum { CX0 = PIRR_WIN_W / 2 - 200, CY0 = PIRR_WIN_H / 2 - 60,
           CX1 = PIRR_WIN_W / 2 + 200, CY1 = PIRR_WIN_H / 2 + 60 };
    static pxl_t blk[(CX1 - CX0) * (CY1 - CY0)];
    int out_off = 0, hud_off = 0;
    draw_frame(&r, &s);
    for (int y = CY0; y < CY1; y++)
        for (int x = CX0; x < CX1; x++) {
            pxl_t c = fb[y * PIRR_WIN_W + x];
            blk[(y - CY0) * (CX1 - CX0) + (x - CX0)] = c;
            if (c == pirr_palette[PAL_OUTLINE])
                out_off++;
            else if (c == pirr_palette[PAL_HUD])
                hud_off++;
        }

    r.show_help = 1;
    int out_on = 0, hud_on = 0, acc_on = 0, acc_off = 0;
    for (int i = 0; i < PIRR_WIN_W * PIRR_WIN_H; i++)
        if (fb[i] == pirr_palette[PAL_ACCENT])
            acc_off++;   /* the [f] context hint under the sprite */
    draw_frame(&r, &s);
    for (int y = CY0; y < CY1; y++)
        for (int x = CX0; x < CX1; x++) {
            pxl_t c = fb[y * PIRR_WIN_W + x];
            if (c == pirr_palette[PAL_OUTLINE])
                out_on++;
            else if (c == pirr_palette[PAL_HUD])
                hud_on++;
        }
    for (int i = 0; i < PIRR_WIN_W * PIRR_WIN_H; i++)
        if (fb[i] == pirr_palette[PAL_ACCENT])
            acc_on++;    /* panel border + centered title over the panel */
    assert(out_on > out_off + 5000);   /* the panel covers the block center */
    assert(hud_on > hud_off);          /* the key lines are drawn */
    assert(acc_on > acc_off + 1000);   /* accent border + title on the panel */

    r.show_help = 0;
    draw_frame(&r, &s);
    for (int y = CY0; y < CY1; y++)
        for (int x = CX0; x < CX1; x++)
            assert(fb[y * PIRR_WIN_W + x] ==
                   blk[(y - CY0) * (CX1 - CX0) + (x - CX0)]);
}

/* Zoom z scales tiles, sprite and text together (base tile stays 16 px):
 * at z=2 the canvas is still fully covered, the player stays centered, and
 * the message line is drawn scaled at the bottom. The zoom factor is
 * clamped to 1..4. */
static void
test_render_zoom(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &wbuf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    static pirr_render_t r;
    pirr_render_init(&r, &s);
    assert(r.zoom == 2);   /* default zoom = middle of the 1..4 range */

    pirr_sim_apply(&s, PIRR_ACTION_DRINK);   /* posts a message */
    assert(r.msg[0] == '\0');                /* not posted until drawn */

    for (int z = 1; z <= 4; z++) {
        r.zoom = z;
        draw_frame(&r, &s);
        /* full coverage at this zoom, player centered */
        assert(fb[0] != 0);
        assert(fb[PIRR_WIN_W - 1] != 0);
        assert(fb[(PIRR_WIN_H - 1) * PIRR_WIN_W] != 0);
        assert(fb[PIRR_WIN_H * PIRR_WIN_W - 1] != 0);
        assert(fb[PIRR_WIN_H / 2 * PIRR_WIN_W + PIRR_WIN_W / 2] ==
               pirr_palette[PAL_CLOTH]);
        /* the message line is drawn scaled near the bottom (the scan is
         * clamped to the canvas width: 300*z overflows fb at z=4) */
        int hud = 0;
        int xw = 300 * z;
        if (xw > PIRR_WIN_W)
            xw = PIRR_WIN_W;
        for (int y = PIRR_WIN_H - 13 * z; y < PIRR_WIN_H; y++)
            for (int x = 0; x < xw; x++)
                if (fb[y * PIRR_WIN_W + x] == pirr_palette[PAL_HUD])
                    hud++;
        assert(hud > 0);
    }

    r.zoom = 99;   /* clamped to 4, still covered and centered */
    draw_frame(&r, &s);
    assert(fb[0] != 0 && fb[PIRR_WIN_H * PIRR_WIN_W - 1] != 0);
    assert(fb[PIRR_WIN_H / 2 * PIRR_WIN_W + PIRR_WIN_W / 2] ==
           pirr_palette[PAL_CLOTH]);

    r.zoom = 1;   /* back to 1x: two consecutive frames are identical */
    draw_frame(&r, &s);
    static pxl_t ref[PIRR_WIN_W * PIRR_WIN_H];
    memcpy(ref, fb, sizeof fb);
    draw_frame(&r, &s);
    assert(memcmp(ref, fb, sizeof fb) == 0);
}

/* Every living entity is drawn, not just the player: a second entity
 * pushed next to the player gets its sprite at the expected screen
 * position; a dead entity is skipped. */
static void
test_render_all_entities(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &wbuf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    /* offset above-right: clear of the [f] hint drawn under the player */
    const int id = pirr_entity_push(&s.ents, p->base.x + 2, p->base.y - 2);
    assert(id > 0);
    pirr_entity_t *e = pirr_entity_get(&s.ents, id);
    assert(e);
    static pirr_render_t r;
    pirr_render_init(&r, &s);
    r.zoom = 1;   /* sprite positions are asserted at 1x */

    draw_frame(&r, &s);
    /* screen position of the second entity's sprite center (camera on
     * the player, 1x zoom): center + (delta tiles) * 16 */
    const int sx = PIRR_WIN_W / 2 + (e->base.x - p->base.x) * PIRR_TILE_PX;
    const int sy = PIRR_WIN_H / 2 + (e->base.y - p->base.y) * PIRR_TILE_PX;
    assert(fb[sy * PIRR_WIN_W + sx] == pirr_palette[PAL_CLOTH]);
    /* the player is still at the screen center */
    assert(fb[PIRR_WIN_H / 2 * PIRR_WIN_W + PIRR_WIN_W / 2] ==
           pirr_palette[PAL_CLOTH]);

    e->dead = 1;
    draw_frame(&r, &s);
    assert(fb[sy * PIRR_WIN_W + sx] != pirr_palette[PAL_CLOTH]);
}

int
main(void) {
    test_render_offscreen();
    test_render_marker();
    test_render_death_screen();
    test_render_follows_canvas_size();
    test_render_covers_odd_canvas();
    test_render_covers_screen_larger_than_window();
    test_render_action_message();
    test_render_dev_hud_toggle_and_outline();
    test_render_message_repeat();
    test_render_help_overlay();
    test_render_zoom();
    test_render_all_entities();
    printf("test_app_render OK\n");
    return 0;
}
