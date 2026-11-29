#ifndef PIRR_RENDER_H
#define PIRR_RENDER_H

/* Rendering glue: world tiles -> tileset, camera centered on the player,
 * one sprite per living entity (the player is entity 0), need keywords
 * (P2 persistent, P3 blinking) plus the wound keyword on the same ramp,
 * all centered on the sprite, one message line
 * (action results from the sim's last_result, tier transitions, re-posted
 * at intervals while a P2/P3 alert is active),
 * the contextual [f] hint centered under the sprite, the dev HUD (clock,
 * seed, position, tile values, numeric needs) behind the F2 toggle, pack
 * panel behind i, a transient help overlay behind ? (opaque dark panel,
 * the readable convention for a modal), keyboard zoom +/- (zoom factor on
 * tiles, sprite and text; base tile stays 16 px). No HUD text by default;
 * all text over the map carries a dark outline, no backdrop: the map stays
 * bare. When the player is dead, the death screen (survival time, cause,
 * seed) replaces the world. No bars: tiers only. */

#include "pxl.h"

#include "pirr.h"   /* umbrella: core headers resolve regardless of -I order */
#include "tiles.h"

/* Default window size (60x45 tiles). The interactive window may differ:
 * --width/--height at launch, fullscreen on F11. The render reads the
 * actual canvas size at draw time; offscreen shots use this default. */
#define PIRR_WIN_W 960
#define PIRR_WIN_H 720

typedef struct {
    pirr_tileset_t tiles;
    unsigned frame;                      /* draw counter, drives the blink */
    int      prev_tier[PIRR_NEED_COUNT]; /* tiers at the previous frame */
    int      prev_wound;                 /* wound severity at previous frame */
    uint32_t prev_seq;                   /* sim result_seq already posted */
    char     msg[96];                    /* bottom message line */
    int      show_inv;                   /* pack panel toggle (i) */
    int      show_dev;                   /* dev HUD toggle (F2), off by default */
    int      show_help;                  /* help overlay toggle (?), off */
    int      zoom;                       /* zoom factor 1..4 (+/-), 2 by default */
    int      facing;                     /* +1 right / -1 left: app-side only,
                                            set from the last move key in main,
                                            never folded into sim or hash */
} pirr_render_t;

void pirr_render_init(pirr_render_t *r, pirr_sim_t *sim);

/* Draw one frame: tile grid + sprite + dev HUD. */
void pirr_render_draw(pirr_render_t *r, pirr_sim_t *sim, pxl_canvas_t *cnv);

#endif /* PIRR_RENDER_H */
