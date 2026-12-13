#ifndef PIRR_PALETTE_H
#define PIRR_PALETTE_H

/* The game palette: the single source of hue. Sprite, shadow and HUD
 * use exact entries; terrain scales a base entry's brightness, never
 * a new hue. */

#include "pxl.h"

enum {
    PAL_WATER = 0,
    PAL_SAND,
    PAL_GRASS,
    PAL_FOREST,
    PAL_ROCK_DARK,
    PAL_ROCK,
    PAL_HUD,
    PAL_SHADOW,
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

static const pxl_t PIRR_PALETTE[PAL_COUNT] = {
    [PAL_WATER]     = PXL_ARGB(0xFF, 0x2a, 0x4d, 0x8f),
    [PAL_SAND]      = PXL_ARGB(0xFF, 0xc2, 0xa8, 0x72),
    [PAL_GRASS]     = PXL_ARGB(0xFF, 0x5a, 0x8a, 0x3c),
    [PAL_FOREST]    = PXL_ARGB(0xFF, 0x3c, 0x6e, 0x38),
    [PAL_ROCK_DARK] = PXL_ARGB(0xFF, 0x55, 0x52, 0x5e),
    [PAL_ROCK]      = PXL_ARGB(0xFF, 0x7a, 0x76, 0x82),
    [PAL_HUD]       = PXL_ARGB(0xFF, 0xd8, 0xd8, 0xd0),
    [PAL_SHADOW]    = PXL_ARGB(0xFF, 0x24, 0x23, 0x2e),
    [PAL_OUTLINE]   = PXL_ARGB(0xFF, 0x24, 0x23, 0x2e),
    [PAL_HAIR]      = PXL_ARGB(0xFF, 0x5b, 0x46, 0x36),
    [PAL_SKIN]      = PXL_ARGB(0xFF, 0xd8, 0xa0, 0x7a),
    [PAL_EYE]       = PXL_ARGB(0xFF, 0x24, 0x23, 0x2e),
    [PAL_CLOTH]     = PXL_ARGB(0xFF, 0x80, 0x88, 0x95),
    [PAL_ACCENT]    = PXL_ARGB(0xFF, 0xb9, 0x5c, 0x3f),
    [PAL_PANTS]     = PXL_ARGB(0xFF, 0x4f, 0x4a, 0x55),
    [PAL_BOOTS]     = PXL_ARGB(0xFF, 0x3b, 0x36, 0x30),
};

#endif /* PIRR_PALETTE_H */
