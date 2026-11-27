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

#define N_TILES (PIRR_WINDOW_W * PIRR_WINDOW_H)
#define MOVE(dx_, dy_) ((pirr_action_t){ .kind = PIRR_ACT_MOVE, \
                                          .dx = (int8_t)(dx_), .dy = (int8_t)(dy_) })

static rlk_tile_t       tile_buf[N_TILES];
static pirr_tile_vals_t vals_buf[N_TILES];
static pirr_chunk_rec_t sum_buf[PIRR_SUM_CAP];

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
    pirr_sim_init(&s, 42, tile_buf, vals_buf, sum_buf);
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
        pirr_sim_init(&s, seed, tile_buf, vals_buf, sum_buf);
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
    pirr_sim_init(&s, 42, tile_buf, vals_buf, sum_buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    p->dead = 1;
    p->dead_cause = PIRR_DEATH_THIRST;
    static pirr_render_t r;
    pirr_render_init(&r, &s);
    draw_frame(&r, &s);
    /* the title band (y = H/2-28, 8 px tall, x from 48) holds accent
     * pixels of "Tu es mort." */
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

int
main(void) {
    test_render_offscreen();
    test_render_marker();
    test_render_death_screen();
    printf("test_app_render OK\n");
    return 0;
}
