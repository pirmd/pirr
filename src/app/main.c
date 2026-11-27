/* pirr - game binary: pxl window, input -> actions -> sim.
 *
 * pirr [-h|--help] [--seed N] [--width W --height H] [--zoom Z]
 *                                                  interactive window
 * pirr --seed N --log J --frames K --shots-dir D       offscreen replay:
 *   K evenly spaced P6 PPM frames, no display needed
 *
 * Without --seed the game starts on seed 1 (same default as headless), no
 * terminal prompt. The window defaults to PIRR_WIN_W x PIRR_WIN_H (960x720);
 * --width/--height override it and F11 toggles fullscreen (the render
 * follows the actual canvas size). F2 toggles the dev HUD, ? the help
 * overlay, +/- zoom the view (1..4, --zoom Z at launch). On death the
 * death screen offers r (replay the same seed), n (next seed, no prompt)
 * and escape (quit).
 *
 * -h/--help: usage on stdout, exit 0; unknown argument: usage on stderr,
 * exit 2. Shots mode: 0 ok, 1 write error, 3 action log error.
 */

#define _POSIX_C_SOURCE 200809L   /* mkdir, sys/stat.h */

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "pxl.h"

#include "pirr.h"
#include "render.h"

/* UX config: CLI defaults and bounds. Window size is in render.h, tile and
 * sprite geometry in tiles.h/sprite.h, colors in palette.h. */
#define PIRR_WIN_MIN       320
#define PIRR_WIN_MAX       7680
#define PIRR_ZOOM_MIN      1
#define PIRR_ZOOM_MAX      4
#define PIRR_ZOOM_DEFAULT  2
#define PIRR_SEED_DEFAULT  1u

static pirr_world_buffers_t wbuf;

static pxl_t fb[PIRR_WIN_W * PIRR_WIN_H];

/* Movement keys: arrows, numpad diagonals, vim hjkl cardinal + yubn
 * diagonal. First triggered key wins, same order as the old if-chain. */
static const struct { pxl_input_code_t key; int8_t dx, dy; } move_keys[] = {
    { PXL_KEYB_UP, 0, -1 },    { PXL_KEYB_DOWN, 0, 1 },
    { PXL_KEYB_RIGHT, 1, 0 },  { PXL_KEYB_LEFT, -1, 0 },
    { PXL_KEYB_KP_7, -1, -1 }, { PXL_KEYB_KP_9, 1, -1 },
    { PXL_KEYB_KP_1, -1, 1 },  { PXL_KEYB_KP_3, 1, 1 },
    { PXL_KEYB_H, -1, 0 },     { PXL_KEYB_J, 0, 1 },
    { PXL_KEYB_K, 0, -1 },     { PXL_KEYB_L, 1, 0 },
    { PXL_KEYB_Y, -1, -1 },    { PXL_KEYB_U, 1, -1 },
    { PXL_KEYB_B, -1, 1 },     { PXL_KEYB_N, 1, 1 },
};

/* Bind a move action if one of the movement keys was triggered. */
static int
move_key(pxl_app_t *app, pirr_action_t *a) {
    for (size_t k = 0; k < sizeof move_keys / sizeof *move_keys; k++)
        if (pxl_app_was_triggered(app, move_keys[k].key)) {
            *a = (pirr_action_t){ .kind = PIRR_ACT_MOVE,
                                  .dx = move_keys[k].dx,
                                  .dy = move_keys[k].dy };
            return 1;
        }
    return 0;
}

/* Write one frame offscreen as dir/shot-%04d.ppm. */
static int
capture(pirr_render_t *view, pirr_sim_t *sim, const char *dir, int k) {
    pxl_buf_t pb = { .data = fb, .width = PIRR_WIN_W, .height = PIRR_WIN_H,
                     .stride = PIRR_WIN_W };
    pxl_canvas_t cnv;
    pxl_canvas_init(&cnv, &pb);
    memset(fb, 0, sizeof(fb));
    pirr_render_draw(view, sim, &cnv);
    char path[1024];
    snprintf(path, sizeof(path), "%s/shot-%04d.ppm", dir, k);
    return pxl_buf_save_ppm(&pb, path);
}

/* Offscreen replay of an action log: capture `frames` PPM shots evenly
 * spaced over the action sequence, the last being the final state. The log
 * defaults to stdin, like headless. */
static int
shots_main(const char *prog, uint64_t seed, const char *log_path,
           long frames, const char *dir, long zoom) {
    const char *jname = log_path ? log_path : "<stdin>";
    FILE *f = log_path ? fopen(log_path, "r") : stdin;
    if (!f) {
        fprintf(stderr, "%s: cannot open action log %s\n", prog, jname);
        return 3;
    }
    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log = { .actions = actions, .cap = PIRR_ACTION_LOG_CAP_MAX };
    const pirr_alog_err_t lr = pirr_action_log_load(f, &log);
    fclose(f);
    if (lr == PIRR_ALOG_E_HEADER) {
        fprintf(stderr, "%s: %s: missing \"%s\" header\n", prog, jname,
                PIRR_ACTION_LOG_MAGIC);
        return 3;
    }
    if (lr == PIRR_ALOG_E_LINE) {
        fprintf(stderr, "%s: %s: malformed line: %s", prog, jname,
                log.err_line);
        return 3;
    }
    if (lr == PIRR_ALOG_E_CAP) {
        fprintf(stderr, "%s: action log too large\n", prog);
        return 3;
    }
    const long n = (long)log.n;

    if (mkdir(dir, 0777) != 0 && errno != EEXIST) {
        fprintf(stderr, "%s: cannot create %s: %s\n", prog, dir,
                strerror(errno));
        return 1;
    }
    if (frames < 1)
        frames = 1;
    if (n == 0)
        frames = 1;          /* empty log: capture the initial state */
    else if (frames > n)
        frames = n;

    pirr_sim_t sim;
    pirr_sim_init(&sim, seed, &wbuf);
    static pirr_render_t view;
    pirr_render_init(&view, &sim);
    view.zoom = (int)zoom;

    long applied = 0;
    for (long k = 0; k < frames; k++) {
        long target = n > 0 ? (k + 1) * n / frames : 0;
        while (applied < target) {
            pirr_sim_apply(&sim, actions[applied]);
            applied++;
        }
        if (capture(&view, &sim, dir, (int)k) != 0) {
            fprintf(stderr, "%s: cannot write shot %ld in %s\n", prog, k, dir);
            return 1;
        }
    }
    return 0;
}

static void
usage(const char *prog, FILE *out) {
    fprintf(out,
            "usage: %s [-h|--help] [--seed N] [--width W] [--height H]"
            " [--zoom Z] [--log FILE] [--frames K] [--shots-dir DIR]\n"
            "  interactive: window %dx%d by default, seed 1 without --seed,"
            " zoom 2 without --zoom, F11 fullscreen, F2 dev HUD, ? help\n",
            prog, PIRR_WIN_W, PIRR_WIN_H);
}

int
main(int argc, char **argv) {
    /* Program name for the usage line: basename of argv[0]. */
    const char *slash = strrchr(argv[0], '/');
    const char *prog = slash ? slash + 1 : argv[0];

    uint64_t seed = PIRR_SEED_DEFAULT;   /* like headless: no prompt w/o --seed */
    const char *log_path = NULL;
    const char *shots_dir = NULL;
    long frames = 8;
    long win_w = PIRR_WIN_W, win_h = PIRR_WIN_H, zoom = PIRR_ZOOM_DEFAULT;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            usage(prog, stdout);
            return 0;
        } else if (strcmp(a, "--seed") == 0 && i + 1 < argc) {
            seed = strtoull(argv[++i], NULL, 0);
        } else if (strcmp(a, "--zoom") == 0 && i + 1 < argc) {
            char *end = NULL;
            zoom = strtol(argv[++i], &end, 0);
            if (end == argv[i] || *end != '\0' ||
                zoom < PIRR_ZOOM_MIN || zoom > PIRR_ZOOM_MAX) {
                usage(prog, stderr);
                return 2;
            }
        } else if ((strcmp(a, "--width") == 0 || strcmp(a, "--height") == 0)
                   && i + 1 < argc) {
            char *end = NULL;
            long v = strtol(argv[++i], &end, 0);
            if (end == argv[i] || *end != '\0' ||
                v < PIRR_WIN_MIN || v > PIRR_WIN_MAX) {
                usage(prog, stderr);
                return 2;
            }
            if (a[2] == 'w')
                win_w = v;
            else
                win_h = v;
        } else if (strcmp(a, "--log") == 0 && i + 1 < argc) {
            log_path = argv[++i];
        } else if (strcmp(a, "--frames") == 0 && i + 1 < argc) {
            frames = strtol(argv[++i], NULL, 0);
        } else if (strcmp(a, "--shots-dir") == 0 && i + 1 < argc) {
            shots_dir = argv[++i];
        } else {
            usage(prog, stderr);    /* unknown argument */
            return 2;
        }
    }

    if (shots_dir)
        return shots_main(prog, seed, log_path, frames, shots_dir, zoom);

    pxl_app_cfg_t cfg = {
        .title = "pirr",
        .width = (int)win_w,
        .height = (int)win_h,
    };
    pxl_app_t app;
    if (pxl_app_init(&app, &cfg) != PXL_SUCCESS) {
        fprintf(stderr, "pirr: backend init failed\n");
        return 1;
    }

    /* One life per outer iteration: after death the death screen offers
     * r (same seed) or n (next seed, no prompt); escape quits. */
    int quit = 0;
    while (!quit) {
        static pirr_sim_t sim;
        pirr_sim_init(&sim, seed, &wbuf);
        static pirr_render_t view;
        pirr_render_init(&view, &sim);
        view.zoom = (int)zoom;   /* launch zoom, kept across lives */

        /* Turn loop: wait for an event; a key press is one action, which
         * costs its time on the sim clock. */
        int next = 0;
        while (!next && pxl_app_advance_wait(&app)) {
            if (pxl_app_was_triggered(&app, PXL_KEYB_ESCAPE)) {
                quit = 1;
                break;
            }
            /* F11 toggles fullscreen; the next frame's backend buffer has
             * the new size and the render follows it. F2 toggles the dev
             * HUD (raw numbers); neither costs sim time. */
            if (pxl_app_was_triggered(&app, PXL_KEYB_F11))
                (void)pxl_backend_toggle_fullscreen();
            if (pxl_app_was_triggered(&app, PXL_KEYB_F2))
                view.show_dev = !view.show_dev;
            pirr_entity_t *pl = pirr_entity_get(&sim.ents, PIRR_PLAYER_ID);
            assert(pl);
            if (pl->dead) {
                /* death screen: menu keys only, no sim action */
                if (pxl_app_was_triggered(&app, PXL_KEYB_R))
                    next = 1;
                else if (pxl_app_was_triggered(&app, PXL_KEYB_N)) {
                    seed++;   /* new seed without prompt */
                    next = 1;
                }
            } else {
                pirr_action_t a = PIRR_ACTION_NONE;
                if (move_key(&app, &a)) {
                    /* movement bound from the table */
                } else if (pxl_app_was_triggered(&app, PXL_KEYB_SPACE))
                    a = PIRR_ACTION_WAIT;
                else if (pxl_app_was_triggered(&app, PXL_KEYB_P))
                    a = PIRR_ACTION_PLACE;
                else if (pxl_app_was_triggered(&app, PXL_KEYB_F)) {
                    /* contextual: drink at water, cut forest, take pickables */
                    a = pirr_context_action(&sim, PIRR_PLAYER_ID);
                } else if (pxl_app_was_triggered(&app, PXL_KEYB_E)) {
                    /* eat the first edible item in the pack */
                    for (int i = 0; i < pl->inv_n; i++)
                        if (pl->inv[i].nutrition > 0.0f) {
                            a = (pirr_action_t){ .kind = PIRR_ACT_EAT,
                                                 .arg = (uint8_t)i };
                            break;
                        }
                } else if (pxl_app_was_triggered(&app, PXL_KEYB_C))
                    a = PIRR_ACTION_CLEAN;
                else if (pxl_app_was_triggered(&app, PXL_KEYB_R))
                    a = PIRR_ACTION_REST;
                else if (pxl_app_was_triggered(&app, PXL_KEYB_S))
                    a = PIRR_ACTION_SLEEP;
                else if (pxl_app_was_triggered(&app, PXL_KEYB_I))
                    view.show_inv = !view.show_inv;   /* HUD toggle, no sim action */
                else if (pxl_app_was_triggered(&app, PXL_KEYB_SLASH))
                    view.show_help = !view.show_help; /* ? help overlay, no sim action */
                else if (pxl_app_was_triggered(&app, PXL_KEYB_EQUAL) ||
                         pxl_app_was_triggered(&app, PXL_KEYB_KP_ADD)) {
                    if (view.zoom < 4)
                        view.zoom++;   /* + zoom in, no sim action */
                } else if (pxl_app_was_triggered(&app, PXL_KEYB_MINUS) ||
                           pxl_app_was_triggered(&app, PXL_KEYB_KP_SUBTRACT)) {
                    if (view.zoom > 1)
                        view.zoom--;   /* - zoom out, no sim action */
                }
                pirr_sim_apply(&sim, a);
            }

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
    }

    pxl_app_deinit(&app);
    return 0;
}
