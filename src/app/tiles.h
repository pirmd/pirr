#ifndef PIRR_TILES_H
#define PIRR_TILES_H

/* Tileset built from the palette and the world tile types: flat fill at
 * the type's palette color, 3 deterministic variants per type (brightness
 * noise from the world seed), each in PIRR_N_SHADES brightness levels for
 * hillshading, plus the character sprite as the last tile. 16x16 pixels
 * per tile, 4 tiles per atlas row. */

#include "pxl.h"

#include "pirr.h"   /* umbrella: core headers resolve regardless of -I order */

#define PIRR_TILE_PX     16
#define PIRR_TILES_PER_ROW 4
#define PIRR_N_VARIANTS  3
#define PIRR_N_SHADES    5

/* Atlas layout: tile ((type * PIRR_N_VARIANTS + variant) * PIRR_N_SHADES
 * + shade), sprite last. Shade 0 is the darkest level. */
#define PIRR_SPRITE_TILE (PIRR_TILE_COUNT * PIRR_N_VARIANTS * PIRR_N_SHADES)
#define PIRR_ATLAS_TILES (PIRR_SPRITE_TILE + 1)
#define PIRR_ATLAS_W     (PIRR_TILES_PER_ROW * PIRR_TILE_PX)
#define PIRR_ATLAS_H     ((PIRR_ATLAS_TILES / PIRR_TILES_PER_ROW) * PIRR_TILE_PX)

typedef struct {
    pxl_t        pixels[PIRR_ATLAS_W * PIRR_ATLAS_H];
    pxl_buf_t    atlas;
    pxl_tileset_t ts;
} pirr_tileset_t;

/* Build the tileset for the given world seed. */
void pirr_tileset_build(pirr_tileset_t *t, uint64_t seed);

/* Atlas tile index for a world tile at a shade level (0 = darkest). */
static inline int
pirr_tile_index(const rlk_tile_t *t, int shade) {
    return (t->type * PIRR_N_VARIANTS + t->variant % PIRR_N_VARIANTS)
           * PIRR_N_SHADES + shade % PIRR_N_SHADES;
}

#endif /* PIRR_TILES_H */
