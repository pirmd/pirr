#ifndef PIRR_TILES_H
#define PIRR_TILES_H

/* Procedural tileset: one flat tile per world kind in 3 variants and
 * PIRR_N_SHADES brightness levels (hillshading), sprite last. */

#include "pxl.h"

#include "pirr.h"

#define PIRR_TILE_PX     16
#define PIRR_TILES_PER_ROW 4
#define PIRR_N_VARIANTS  3
#define PIRR_N_SHADES    5

/* Shade brightness factor and its inverse. tiles.c bakes pirr_shade_factor
 * into the atlas, render.c maps a brightness back with pirr_shade_level:
 * one contract, both sides. */
#define PIRR_SHADE_MIN  0.55f
#define PIRR_SHADE_SPAN 0.70f   /* brightest factor = MIN + SPAN */

static inline float
pirr_shade_factor(int s) {
    return PIRR_SHADE_MIN
         + PIRR_SHADE_SPAN * (float)s / (float)(PIRR_N_SHADES - 1);
}

static inline int
pirr_shade_level(float f) {
    f = rlk_clampf(f, PIRR_SHADE_MIN, PIRR_SHADE_MIN + PIRR_SHADE_SPAN);
    int s = (int)((f - PIRR_SHADE_MIN) / PIRR_SHADE_SPAN
                  * (float)(PIRR_N_SHADES - 1) + 0.5f);
    if (s < 0) return 0;
    if (s >= PIRR_N_SHADES) return PIRR_N_SHADES - 1;
    return s;
}

/* Atlas layout: (kind * PIRR_N_VARIANTS + variant) * PIRR_N_SHADES
 * + shade, sprite last. */
#define PIRR_SPRITE_TILE (PIRR_TILE_COUNT * PIRR_N_VARIANTS * PIRR_N_SHADES)
#define PIRR_ATLAS_TILES (PIRR_SPRITE_TILE + 1)
#define PIRR_ATLAS_W     (PIRR_TILES_PER_ROW * PIRR_TILE_PX)
#define PIRR_ATLAS_H     ((PIRR_ATLAS_TILES / PIRR_TILES_PER_ROW) * PIRR_TILE_PX)

typedef struct {
    pxl_t        pixels[PIRR_ATLAS_W * PIRR_ATLAS_H];
    pxl_buf_t    atlas;
    pxl_tileset_t ts;
    pxl_sprite_t sprite;   /* character: the last atlas tile, 1 frame */
} pirr_tileset_t;

/* pirr_tileset_build builds the tileset for the given world seed. */
void pirr_tileset_build(pirr_tileset_t *t, uint64_t seed);

/* pirr_tile_index returns the atlas tile index for a world tile at a
 * shade level (0 = darkest). */
static inline int
pirr_tile_index(const rlk_tile_t *t, int shade) {
    return (t->kind * PIRR_N_VARIANTS + t->variant % PIRR_N_VARIANTS)
           * PIRR_N_SHADES + shade % PIRR_N_SHADES;
}

#endif /* PIRR_TILES_H */
