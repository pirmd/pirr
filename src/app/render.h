#ifndef PIRR_RENDER_H
#define PIRR_RENDER_H

/* Rendering glue: world tiles -> tileset, camera centered on the player,
 * sprite on top, dev HUD (coordinates, seed, tile values). No game UI. */

#include "pxl.h"

#include "pirr.h"   /* umbrella: same reason (rlk may grow same-named headers) */
#include "tiles.h"

#define PIRR_WIN_W 640
#define PIRR_WIN_H 480

typedef struct {
    pirr_tileset_t tiles;
} pirr_render_t;

void pirr_render_init(pirr_render_t *r, const pirr_sim_t *sim);

/* Draw one frame: tile grid + sprite + dev HUD. */
void pirr_render_draw(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv);

#endif /* PIRR_RENDER_H */
