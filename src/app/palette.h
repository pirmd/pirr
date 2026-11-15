#ifndef PIRR_PALETTE_H
#define PIRR_PALETTE_H

/* The game palette: one file, PAL_COUNT base colors, the single source of hue.
 * Sprite, shadow and HUD pixels use exact entries; terrain tiles scale a
 * base entry per pixel by a deterministic brightness factor (see
 * pirr_tileset_build), so they render as brightness-shaded derivatives of
 * palette colors, never as new hues; anti-aliased text blends two on-screen
 * colors. No hue enters the game outside this palette.
 * Values are (r, g, b) triplets, converted to pxl_t at startup because the
 * pxl_t encoding is endianness-dependent (see pxl_argb). */

#include <stdint.h>

#include "pxl.h"

enum {
    PAL_WATER = 0,
    PAL_WATER_DEEP,
    PAL_SAND,
    PAL_GRASS_DRY,
    PAL_GRASS,
    PAL_FOREST_DEEP,
    PAL_FOREST,
    PAL_ROCK_DARK,
    PAL_ROCK,
    PAL_HUD,
    PAL_SHADOW,
    /* sprite colors (the sprite is a 16x16 palette-index grid) */
    PAL_OUTLINE,
    PAL_HAIR,
    PAL_SKIN,
    PAL_EYE,
    PAL_CLOTH,
    PAL_ACCENT,
    PAL_PANTS,
    PAL_BOOTS,
    PAL_COUNT
};

static const uint8_t PIRR_PALETTE_RGB[PAL_COUNT][3] = {
    [PAL_WATER]       = { 0x2a, 0x4d, 0x8f },
    [PAL_WATER_DEEP]  = { 0x1d, 0x33, 0x66 },
    [PAL_SAND]        = { 0xc2, 0xa8, 0x72 },
    [PAL_GRASS_DRY]   = { 0x9a, 0x9a, 0x5a },
    [PAL_GRASS]       = { 0x5a, 0x8a, 0x3c },
    [PAL_FOREST_DEEP] = { 0x2e, 0x5a, 0x2e },
    [PAL_FOREST]      = { 0x3c, 0x6e, 0x38 },
    [PAL_ROCK_DARK]   = { 0x55, 0x52, 0x5e },
    [PAL_ROCK]        = { 0x7a, 0x76, 0x82 },
    [PAL_HUD]         = { 0xd8, 0xd8, 0xd0 },
    [PAL_SHADOW]      = { 0x24, 0x23, 0x2e },
    [PAL_OUTLINE]     = { 0x24, 0x23, 0x2e },
    [PAL_HAIR]        = { 0x5b, 0x46, 0x36 },
    [PAL_SKIN]        = { 0xd8, 0xa0, 0x7a },
    [PAL_EYE]         = { 0x24, 0x23, 0x2e },
    [PAL_CLOTH]       = { 0x80, 0x88, 0x95 },
    [PAL_ACCENT]      = { 0xb9, 0x5c, 0x3f },
    [PAL_PANTS]       = { 0x4f, 0x4a, 0x55 },
    [PAL_BOOTS]       = { 0x3b, 0x36, 0x30 },
};

/* Filled once by pirr_palette_init() from PIRR_PALETTE_RGB. */
extern pxl_t pirr_palette[PAL_COUNT];

void pirr_palette_init(void);

#endif /* PIRR_PALETTE_H */
