#include <assert.h>
#include <string.h>

#include "rlk.h"
#include "pxl.h"

#include "palette.h"
#include "sprite.h"
#include "tiles.h"

pxl_t pirr_palette[PAL_COUNT];

void
pirr_palette_init(void) {
    for (int i = 0; i < PAL_COUNT; i++)
        pirr_palette[i] = pxl_argb(0xFF,
                                   PIRR_PALETTE_RGB[i][0],
                                   PIRR_PALETTE_RGB[i][1],
                                   PIRR_PALETTE_RGB[i][2]);
}

/* Scale a color's rgb by f, keeping alpha. */
static pxl_t
shade(pxl_t c, float f) {
    f = rlk_clampf(f, 0.0f, 1.0f);   /* variant * noise can push f past 1 */
    uint8_t r = (uint8_t)(pxl_r(c) * f);
    uint8_t g = (uint8_t)(pxl_g(c) * f);
    uint8_t b = (uint8_t)(pxl_b(c) * f);
    return pxl_argb(pxl_a(c), r, g, b);
}

/* Base palette color of a tile type. */
static int
type_pal(int type) {
    switch (type) {
    case PIRR_TILE_WATER:  return PAL_WATER;
    case PIRR_TILE_SAND:   return PAL_SAND;
    case PIRR_TILE_GRASS:  return PAL_GRASS;
    case PIRR_TILE_FOREST: return PAL_FOREST;
    case PIRR_TILE_ROCK:   return PAL_ROCK;
    default:               return PAL_ROCK_DARK;
    }
}

/* Brightness factor of shade level s: 0 = darkest, PIRR_N_SHADES-1 =
 * brightest. Matches the level mapping in render.c. */
static float
shade_factor(int s) {
    return 0.55f + 0.70f * (float)s / (float)(PIRR_N_SHADES - 1);
}

void
pirr_tileset_build(pirr_tileset_t *t, uint64_t seed) {
    assert(t);

    memset(t->pixels, 0, sizeof(t->pixels));
    t->atlas = (pxl_buf_t){ .data = t->pixels, .width = PIRR_ATLAS_W,
                            .height = PIRR_ATLAS_H, .stride = PIRR_ATLAS_W };
    t->ts = (pxl_tileset_t){ .atlas = &t->atlas, .tile_w = PIRR_TILE_PX,
                             .tile_h = PIRR_TILE_PX, .cols = PIRR_TILES_PER_ROW,
                             .rows = PIRR_ATLAS_TILES / PIRR_TILES_PER_ROW };

    /* Terrain tiles: flat fill + deterministic per-pixel brightness noise,
     * per variant (from the seed and the tile position in the atlas) and
     * per shade level (hillshading baked into the atlas). */
    for (int idx = 0; idx < PIRR_SPRITE_TILE; idx++) {
        int base_idx = idx / PIRR_N_SHADES;
        int shade_lvl = idx % PIRR_N_SHADES;
        int type = base_idx / PIRR_N_VARIANTS;
        int variant = base_idx % PIRR_N_VARIANTS;
        pxl_t base = pirr_palette[type_pal(type)];
        float vf = (0.85f + 0.15f * (float)variant) * shade_factor(shade_lvl);
        int col = idx % PIRR_TILES_PER_ROW, row = idx / PIRR_TILES_PER_ROW;
        for (int py = 0; py < PIRR_TILE_PX; py++) {
            for (int px = 0; px < PIRR_TILE_PX; px++) {
                float n = rlk_hash_normf(
                    rlk_hash_at(seed, col * PIRR_TILE_PX + px,
                                row * PIRR_TILE_PX + py, 7));
                t->pixels[(row * PIRR_TILE_PX + py) * PIRR_ATLAS_W +
                          (col * PIRR_TILE_PX + px)] =
                    shade(base, vf * (0.92f + 0.16f * n));
            }
        }
    }

    /* Character sprite: palette indices from the sprite grid. */
    int col = PIRR_SPRITE_TILE % PIRR_TILES_PER_ROW;
    int row = PIRR_SPRITE_TILE / PIRR_TILES_PER_ROW;
    for (int py = 0; py < PIRR_SPRITE_PX; py++) {
        for (int px = 0; px < PIRR_SPRITE_PX; px++) {
            int pal = pirr_sprite_pal(PIRR_SPRITE[py][px]);
            if (pal < 0)
                continue;
            t->pixels[(row * PIRR_TILE_PX + py) * PIRR_ATLAS_W +
                      (col * PIRR_TILE_PX + px)] = pirr_palette[pal];
        }
    }
}
