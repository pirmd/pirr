#ifndef PIRR_RENDER_H
#define PIRR_RENDER_H

/* Rendering glue over the core onto the pxl canvas, camera centered on
 * the player. The map stays bare: outlined text, no backdrop, panels
 * only on toggle. */

#include "pxl.h"

#include "pirr.h"
#include "tiles.h"

/* Initial window size; the live window is resizable, shots render at
 * this fixed size. */
#define PIRR_WIN_W 960
#define PIRR_WIN_H 720

/* Zoom bounds: view.zoom stays inside, draw clamps whatever it gets. */
#define PIRR_ZOOM_MIN 1
#define PIRR_ZOOM_MAX 4

typedef struct {
    pirr_tileset_t tiles;
    unsigned frame;                      /* draw counter, drives the blink */
    int      prev_tier[PIRR_NEED_COUNT]; /* tiers at the previous frame */
    int      prev_wound;                 /* wound severity at previous frame */
    uint32_t prev_seq;                   /* sim result_seq already posted */
    char     msg[96];                    /* bottom message line */
    int      show_inv;                   /* pack panel toggle (i) */
    int      show_dev;                   /* dev HUD toggle (F2) */
    int      show_help;                  /* help overlay toggle (?) */
    int      zoom;                       /* zoom factor 1..4, default 2 */
    int      facing;                     /* +1 right / -1 left */
} pirr_render_t;

/* pirr_render_face sets the app-side facing from the last horizontal
 * move: never folded into the sim or the hash. */
static inline void
pirr_render_face(pirr_render_t *r, const pirr_action_t *a) {
    if (a->kind == PIRR_ACT_MOVE && a->dx != 0)
        r->facing = a->dx > 0 ? 1 : -1;
}

/* pirr_render_init builds the tileset from the world seed and baselines
 * the alert trackers from the player state. */
void pirr_render_init(pirr_render_t *r, pirr_sim_t *sim);

void pirr_render_draw(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv);

#endif /* PIRR_RENDER_H */
