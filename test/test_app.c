/* App-layer unit tests, headless: palette, tileset generation, tile index
 * mapping, and an offscreen render (a pxl canvas over a plain pixel buffer
 * -- no window, no display). Links the app's tiles.c/render.c + libpxl. */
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
#define MOVE(dx_, dy_) ((pirr_action_t){ PIRR_ACT_MOVE, (int8_t)(dx_), (int8_t)(dy_) })

static rlk_tile_t       tile_buf[N_TILES];
static pirr_tile_vals_t vals_buf[N_TILES];
static pirr_chunk_rec_t sum_buf[PIRR_SUM_CAP];

static pxl_t fb[PIRR_WIN_W * PIRR_WIN_H];

/* --- palette ------------------------------------------------------------- */

static void
test_palette(void) {
    assert(PAL_COUNT == (int)(sizeof(PIRR_PALETTE_RGB) / sizeof(PIRR_PALETTE_RGB[0])));
    pirr_palette_init();
    for (int i = 0; i < PAL_COUNT; i++) {
        assert(pxl_a(pirr_palette[i]) == 0xFF);
        assert(pxl_r(pirr_palette[i]) == PIRR_PALETTE_RGB[i][0]);
        assert(pxl_g(pirr_palette[i]) == PIRR_PALETTE_RGB[i][1]);
        assert(pxl_b(pirr_palette[i]) == PIRR_PALETTE_RGB[i][2]);
    }
    pxl_t copy[PAL_COUNT];
    memcpy(copy, pirr_palette, sizeof(copy));
    pirr_palette_init();
    assert(memcmp(copy, pirr_palette, sizeof(copy)) == 0);   /* idempotent */
}

/* --- tileset ------------------------------------------------------------- */

static const pxl_t *
tile_pixels(const pirr_tileset_t *t, int idx) {
    int col = idx % PIRR_TILES_PER_ROW, row = idx / PIRR_TILES_PER_ROW;
    return &t->pixels[(row * PIRR_TILE_PX) * PIRR_ATLAS_W + col * PIRR_TILE_PX];
}

static long
tile_lum(const pirr_tileset_t *t, int idx) {
    const pxl_t *p = tile_pixels(t, idx);
    long sum = 0;
    for (int py = 0; py < PIRR_TILE_PX; py++)
        for (int px = 0; px < PIRR_TILE_PX; px++) {
            pxl_t c = p[py * PIRR_ATLAS_W + px];
            sum += pxl_r(c) + pxl_g(c) + pxl_b(c);
        }
    return sum;
}

static void
test_tileset_geometry(void) {
    static pirr_tileset_t t;
    pirr_palette_init();
    pirr_tileset_build(&t, 42);
    assert(PIRR_SPRITE_TILE == PIRR_TILE_COUNT * PIRR_N_VARIANTS * PIRR_N_SHADES);
    assert(t.atlas.data == t.pixels);
    assert(t.atlas.width == PIRR_ATLAS_W && t.atlas.height == PIRR_ATLAS_H);
    assert(t.atlas.stride == PIRR_ATLAS_W);
    assert(t.ts.atlas == &t.atlas);
    assert(t.ts.tile_w == PIRR_TILE_PX && t.ts.tile_h == PIRR_TILE_PX);
    assert(t.ts.cols == PIRR_TILES_PER_ROW);
    assert(t.ts.rows == PIRR_ATLAS_TILES / PIRR_TILES_PER_ROW);
}

static void
test_tileset_determinism(void) {
    static pirr_tileset_t a, b;
    pirr_palette_init();
    pirr_tileset_build(&a, 42);
    pirr_tileset_build(&b, 42);
    assert(memcmp(a.pixels, b.pixels, sizeof(a.pixels)) == 0);
    pirr_tileset_build(&b, 43);
    assert(memcmp(a.pixels, b.pixels, sizeof(a.pixels)) != 0);
}

static void
test_tileset_content(void) {
    static pirr_tileset_t t;
    pirr_palette_init();
    pirr_tileset_build(&t, 42);

    /* every terrain pixel is opaque; only the sprite tile may be
     * transparent */
    int scol = PIRR_SPRITE_TILE % PIRR_TILES_PER_ROW;
    int srow = PIRR_SPRITE_TILE / PIRR_TILES_PER_ROW;
    for (int y = 0; y < PIRR_ATLAS_H; y++)
        for (int x = 0; x < PIRR_ATLAS_W; x++) {
            if (x / PIRR_TILE_PX == scol && y / PIRR_TILE_PX == srow)
                continue;
            assert(pxl_a(t.pixels[y * PIRR_ATLAS_W + x]) == 0xFF);
        }

    /* hillshading baked in the atlas: mean luminance is non-decreasing
     * with the shade level and strictly darker at level 0 than at the
     * brightest level, for every type and variant (top levels can clamp
     * to the base color, hence non-strict) */
    for (int type = 0; type < PIRR_TILE_COUNT; type++)
        for (int v = 0; v < PIRR_N_VARIANTS; v++) {
            long prev = -1, first = -1;
            for (int s = 0; s < PIRR_N_SHADES; s++) {
                long lum = tile_lum(&t, (type * PIRR_N_VARIANTS + v) *
                                       PIRR_N_SHADES + s);
                if (s == 0)
                    first = lum;
                else
                    assert(lum >= prev);
                prev = lum;
            }
            assert(prev > first);
        }

    /* variants of one type differ */
    int i0 = (PIRR_TILE_GRASS * PIRR_N_VARIANTS + 0) * PIRR_N_SHADES + 2;
    int i1 = (PIRR_TILE_GRASS * PIRR_N_VARIANTS + 1) * PIRR_N_SHADES + 2;
    assert(memcmp(tile_pixels(&t, i0), tile_pixels(&t, i1),
                  PIRR_TILE_PX * PIRR_TILE_PX * sizeof(pxl_t)) != 0
           || tile_lum(&t, i0) != tile_lum(&t, i1));

    /* sprite tile: opaque pixels use palette colors only, and it carries
     * both the outline and the accent of the marker scheme */
    int nonzero = 0, outline = 0, accent = 0;
    const pxl_t *sp = tile_pixels(&t, PIRR_SPRITE_TILE);
    for (int py = 0; py < PIRR_TILE_PX; py++)
        for (int px = 0; px < PIRR_TILE_PX; px++) {
            pxl_t c = sp[py * PIRR_ATLAS_W + px];
            if (c == 0)
                continue;
            nonzero++;
            int in_pal = 0;
            for (int i = 0; i < PAL_COUNT; i++)
                if (c == pirr_palette[i])
                    in_pal = 1;
            assert(in_pal);
            if (c == pirr_palette[PAL_OUTLINE]) outline = 1;
            if (c == pirr_palette[PAL_ACCENT])  accent = 1;
        }
    assert(nonzero > 0 && outline && accent);
}

static void
test_tile_index(void) {
    static char seen[PIRR_SPRITE_TILE];
    memset(seen, 0, sizeof(seen));
    int n = 0;
    for (int type = 0; type < PIRR_TILE_COUNT; type++)
        for (int v = 0; v < PIRR_N_VARIANTS; v++)
            for (int s = 0; s < PIRR_N_SHADES; s++) {
                rlk_tile_t t = { .type = (uint8_t)type, .variant = (uint8_t)v };
                int idx = pirr_tile_index(&t, s);
                assert(idx >= 0 && idx < PIRR_SPRITE_TILE);
                assert(!seen[idx]);          /* bijection onto the atlas */
                seen[idx] = 1;
                n++;
                assert(pirr_tile_index(&t, s + PIRR_N_SHADES) == idx);
            }
    assert(n == PIRR_SPRITE_TILE);
}

/* --- offscreen render ------------------------------------------------------ */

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
    rlk_entity_t *p = rlk_entity_get(&s.ents, PIRR_PLAYER_ID);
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
        rlk_entity_t *p = rlk_entity_get(&s.ents, PIRR_PLAYER_ID);
        assert(p);
        int ox = p->x, oy = p->y;
        assert(pirr_sim_apply(&s, PIRR_ACTION_PLACE) == 0);
        const rlk_tile_t *t = pirr_world_tile(&s.world, ox, oy);
        assert(t && (t->flags & PIRR_TILE_FLAG_MARKED));

        int moved = 0;
        for (int d = 0; d < 4 && !moved; d++) {
            int x0 = p->x, y0 = p->y;
            pirr_sim_apply(&s, dirs[d]);
            moved = (p->x != x0 || p->y != y0);
        }
        if (!moved)
            continue;   /* no walkable neighbor at spawn: next seed */

        static pirr_render_t r;
        pirr_render_init(&r, &s);
        draw_frame(&r, &s);

        /* marked tile center, in screen coords: screen = world + offset,
         * and the camera offset centers the player tile on screen */
        int mx = PIRR_WIN_W / 2 + (ox - p->x) * PIRR_TILE_PX;
        int my = PIRR_WIN_H / 2 + (oy - p->y) * PIRR_TILE_PX;
        assert(mx >= 0 && mx + 4 < PIRR_WIN_W && my >= 0 && my < PIRR_WIN_H);
        assert(fb[my * PIRR_WIN_W + mx] == pirr_palette[PAL_ACCENT]);
        assert(fb[my * PIRR_WIN_W + mx + 4] == pirr_palette[PAL_OUTLINE]);
        assert(fb[my * PIRR_WIN_W + mx + 5] != pirr_palette[PAL_OUTLINE]);
        return;
    }
    assert(0);   /* no seed in 1..64 with a walkable spawn neighbor */
}

int
main(void) {
    test_palette();
    test_tileset_geometry();
    test_tileset_determinism();
    test_tileset_content();
    test_tile_index();
    test_render_offscreen();
    test_render_marker();
    printf("test_app OK\n");
    return 0;
}
