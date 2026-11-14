/* pirr - game binary: pxl window, turn-by-turn input -> actions -> sim. */

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pxl.h"

#include "pirr.h"
#include "render.h"

static rlk_tile_t       tile_buf[PIRR_WINDOW_W * PIRR_WINDOW_H];
static pirr_tile_vals_t vals_buf[PIRR_WINDOW_W * PIRR_WINDOW_H];
static pirr_chunk_rec_t sum_buf[PIRR_SUM_CAP];

int
main(int argc, char **argv) {
    /* Program name for the title and usage line: basename of argv[0]
     * (ICCCM window instance-name convention). */
    const char *slash = strrchr(argv[0], '/');
    const char *prog = slash ? slash + 1 : argv[0];

    uint64_t seed = 1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
            seed = strtoull(argv[++i], NULL, 0);
        } else {
            fprintf(stderr, "usage: %s [--seed N]\n", prog);
            return 2;
        }
    }

    static pirr_sim_t sim;
    pirr_sim_init(&sim, seed, tile_buf, vals_buf, sum_buf);

    static pirr_render_t view;
    pirr_render_init(&view, &sim);

    pxl_app_cfg_t cfg = {
        .title = prog,
        .width = PIRR_WIN_W,
        .height = PIRR_WIN_H,
    };
    pxl_app_t app;
    if (pxl_app_init(&app, &cfg) != PXL_SUCCESS) {
        fprintf(stderr, "pirr: backend init failed\n");
        return 1;
    }

    /* Turn loop: wait for an event, a key press is one action = one turn. */
    while (pxl_app_advance_wait(&app)) {
        if (pxl_app_was_triggered(&app, PXL_KEYB_ESCAPE))
            break;

        pirr_action_t a = PIRR_ACTION_NONE;
        if (pxl_app_was_triggered(&app, PXL_KEYB_UP))
            a = (pirr_action_t){ PIRR_ACT_MOVE, 0, -1 };
        else if (pxl_app_was_triggered(&app, PXL_KEYB_DOWN))
            a = (pirr_action_t){ PIRR_ACT_MOVE, 0, 1 };
        else if (pxl_app_was_triggered(&app, PXL_KEYB_RIGHT))
            a = (pirr_action_t){ PIRR_ACT_MOVE, 1, 0 };
        else if (pxl_app_was_triggered(&app, PXL_KEYB_LEFT))
            a = (pirr_action_t){ PIRR_ACT_MOVE, -1, 0 };
        else if (pxl_app_was_triggered(&app, PXL_KEYB_SPACE))
            a = PIRR_ACTION_WAIT;
        else if (pxl_app_was_triggered(&app, PXL_KEYB_P))
            a = PIRR_ACTION_PLACE;

        pirr_sim_apply(&sim, a);

        pxl_buf_t pb;
        if (pxl_backend_begin_frame(&pb) == PXL_SUCCESS) {
            pxl_canvas_t cnv;
            pxl_canvas_init(&cnv, &pb);
            /* opaque black; raw pxl_t literals are endianness-dependent,
             * always go through pxl_argb (see pxl/color.h) */
            pxl_canvas_set_color(&cnv, pxl_argb(0xFF, 0, 0, 0));
            pxl_canvas_clear(&cnv);
            pirr_render_draw(&view, &sim, &cnv);
            (void)pxl_backend_end_frame();
        }
    }

    pxl_app_deinit(&app);
    return 0;
}
