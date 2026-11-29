#ifndef PIRR_SPRITE_H
#define PIRR_SPRITE_H

/* Character sprite: one 16x16 grid of palette indices, '.' = transparent.
 * Line 15 stays empty: the ground shadow is generated in code, never
 * drawn into the sprite. */

#include "palette.h"

#define PIRR_SPRITE_PX 16

static const char PIRR_SPRITE[PIRR_SPRITE_PX][PIRR_SPRITE_PX + 1] = {
    "................",
    "......OOOO......",
    ".....OHHHHO.....",
    "....OHHHHHHO....",
    "....OHSSSSHO....",
    "....OSSSESEO....",
    "....OSSSSSSO....",
    "...OAAAAAAAAO...",
    "..OOCCCCCCCCOO..",
    "..OSCCCCCCCCSO..",
    "..OOCCCCCCCCOO..",
    "...OAAAAAAAAO...",
    "....OPPOOPPO....",
    "....OPPOOPPO....",
    "....OBB..BBO....",
    "................",
};

static inline int
pirr_sprite_pal(char c) {
    switch (c) {
    case 'O': return PAL_OUTLINE;
    case 'H': return PAL_HAIR;
    case 'S': return PAL_SKIN;
    case 'E': return PAL_EYE;
    case 'C': return PAL_CLOTH;
    case 'A': return PAL_ACCENT;
    case 'P': return PAL_PANTS;
    case 'B': return PAL_BOOTS;
    default:  return -1;   /* '.' */
    }
}

#endif /* PIRR_SPRITE_H */
