#ifndef PIRR_RENDER_H
#define PIRR_RENDER_H

/* Rendering glue: world tiles -> tileset, camera centered on the player,
 * sprite on top, need keywords (P2 persistent, P3 blinking) plus the wound
 * keyword on the same ramp, one message line on tier transitions, dev HUD
 * (clock, seed, position, tile values, numeric needs), pack panel on
 * toggle. When the player is dead, the death screen (survival time, cause,
 * seed) replaces the world. No bars: tiers only. */

#include "pxl.h"

#include "pirr.h"   /* umbrella: core headers resolve regardless of -I order */
#include "tiles.h"

#define PIRR_WIN_W 640
#define PIRR_WIN_H 480

typedef struct {
    pirr_tileset_t tiles;
    unsigned frame;                      /* draw counter, drives the blink */
    int      prev_tier[PIRR_NEED_COUNT]; /* tiers at the previous frame */
    int      prev_wound;                 /* wound severity at previous frame */
    char     msg[96];                    /* bottom message line */
    int      show_inv;                   /* pack panel toggle */
} pirr_render_t;

void pirr_render_init(pirr_render_t *r, pirr_sim_t *sim);

/* Draw one frame: tile grid + sprite + dev HUD. */
void pirr_render_draw(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv);

#endif /* PIRR_RENDER_H */
