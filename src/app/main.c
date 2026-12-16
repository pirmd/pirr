/* pirr - game binary: pxl window, input -> actions -> sim. */

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pxl.h"

#include "pirr.h"
#include "replay.h"
#include "render.h"

#define PIRR_SEED_DEFAULT  1u

static pirr_world_buffers_t wbuf;

static pxl_t fb[PIRR_WIN_W * PIRR_WIN_H];

/* Movement keys; the first triggered one wins. */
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

static void
usage(const char *prog, FILE *out) {
    fprintf(out,
            "usage: %s [-h|--help] [--seed N]\n"
            "       %s shots [STEP] [log]\n"
            "  interactive: window %dx%d, drag or F11 to resize;"
            " seed %u by default\n"
            "  shots: one PPM frame on stdout; STEP = state after STEP"
            " actions (default: the whole log); [log] '-' reads stdin\n",
            prog, prog, PIRR_WIN_W, PIRR_WIN_H, PIRR_SEED_DEFAULT);
}

static int
bad_usage(const char *prog) {
    usage(prog, stderr);
    return 2;
}

/* Strict base-agnostic long parse within [lo..hi]; -1 on any mismatch. */
static int
parse_long(const char *s, long lo, long hi, long *out) {
    char *end = NULL;
    const long v = strtol(s, &end, 0);
    if (end == s || *end != '\0' || v < lo || v > hi)
        return -1;
    *out = v;
    return 0;
}

/* shots [STEP] [log]: one PPM frame on stdout. */
static int
cmd_shots(const char *prog, int argc, char **argv) {
    long step = -1;                 /* -1 = the whole log */
    const char *log_path = NULL;
    int have_log = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--seed") == 0) {
            fprintf(stderr, "%s: --seed is interactive-only; the action"
                    " log carries its seed\n", prog);
            return 2;
        }
        if (a[0] == '-' && a[1] != '\0') {
            usage(prog, stderr);
            return 2;
        }
        long v;
        if (step < 0 && parse_long(a, 0, LONG_MAX, &v) == 0) {
            step = v;
            continue;
        }
        if (have_log) {
            usage(prog, stderr);
            return 2;
        }
        have_log = 1;
        if (strcmp(a, "-") != 0)
            log_path = a;
    }
    const char *logname = log_path ? log_path : "<stdin>";
    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log = { .actions = actions, .cap = PIRR_ACTION_LOG_CAP_MAX };
    const pirr_action_log_err_t lr =
        log_path ? pirr_action_log_load_path(log_path, &log)
                 : pirr_action_log_load(stdin, &log);
    if (lr == PIRR_ACTION_LOG_E_OPEN) {
        fprintf(stderr, "%s: cannot open action log %s\n", prog, logname);
        return 3;
    }
    if (lr == PIRR_ACTION_LOG_E_HEADER) {
        fprintf(stderr, "%s: %s: missing \"%s\" header\n", prog, logname,
                PIRR_ACTION_LOG_MAGIC);
        return 3;
    }
    if (lr == PIRR_ACTION_LOG_E_SEED) {
        fprintf(stderr, "%s: %s: no \"# seed N\" line\n", prog, logname);
        return 3;
    }
    if (lr == PIRR_ACTION_LOG_E_LINE) {
        fprintf(stderr, "%s: %s: malformed line: %s", prog, logname,
                log.err_line);
        return 3;
    }
    if (lr == PIRR_ACTION_LOG_E_CAP) {
        fprintf(stderr, "%s: action log too large\n", prog);
        return 3;
    }
    const long n = (long)log.n;
    if (step > n) {
        fprintf(stderr, "%s: step %ld out of range [0..%ld]\n", prog, step, n);
        return 2;
    }
    if (step < 0)
        step = n;

    /* the shared replay engine: the log replays exactly like pirr-cli */
    static pirr_replay_t rp;
    pirr_replay_init(&rp, &log, log.seed);
    static pirr_render_t view;
    pirr_render_init(&view, &rp.sim);
    while (rp.step < step) {
        pirr_replay_step(&rp);
        pirr_render_face(&view, &rp.actions[rp.step - 1]);
    }

    pxl_buf_t pb = { .data = fb, .width = PIRR_WIN_W, .height = PIRR_WIN_H,
                     .stride = PIRR_WIN_W };
    pxl_canvas_t cnv;
    pxl_canvas_init(&cnv, &pb);
    memset(fb, 0, sizeof(fb));
    pirr_render_draw(&view, &rp.sim, &cnv);
    return pxl_buf_write_ppm(&pb, stdout);
}

/* Parse argv into the interactive seed. Returns 0 to continue, 1 when
 * -h/--help was printed, 2 on a usage error. */
static int
parse_args(int argc, char **argv, const char *prog, uint64_t *seed) {
    enum { OPT_U64 = 'u', OPT_FLAG = 'f' };
    typedef struct {
        const char *name;
        int kind;               /* OPT_* */
        void *dst;
    } opt_t;
    const opt_t opts[] = {
        { "-h", OPT_FLAG, NULL },     { "--help", OPT_FLAG, NULL },
        { "--seed", OPT_U64, seed },
    };
    for (int i = 1; i < argc; i++) {
        const opt_t *o = NULL;
        for (size_t k = 0; k < sizeof opts / sizeof *opts; k++)
            if (strcmp(argv[i], opts[k].name) == 0) {
                o = &opts[k];
                break;
            }
        if (!o || (o->kind != OPT_FLAG && i + 1 >= argc))
            return bad_usage(prog);     /* unknown option or missing value */
        if (o->kind == OPT_FLAG) {
            usage(prog, stdout);
            return 1;
        }
        char *end = NULL;
        const uint64_t n = strtoull(argv[++i], &end, 0);
        if (end == argv[i] || *end != '\0')
            return bad_usage(prog);
        *(uint64_t *)o->dst = n;
    }
    return 0;
}

int
main(int argc, char **argv) {
    const char *slash = strrchr(argv[0], '/');
    const char *prog = slash ? slash + 1 : argv[0];

    if (argc >= 2 && strcmp(argv[1], "shots") == 0)
        return cmd_shots(prog, argc - 1, argv + 1);

    uint64_t seed = PIRR_SEED_DEFAULT;
    const int prc = parse_args(argc, argv, prog, &seed);
    if (prc == 1)
        return 0;
    if (prc != 0)
        return 2;

    pxl_app_cfg_t app_cfg = {
        .title = "pirr",
        .width = PIRR_WIN_W,
        .height = PIRR_WIN_H,
        .backend_flags = PXL_BACKEND_RESIZABLE,
    };
    pxl_app_t app;
    const pxl_err_t ae = pxl_app_init(&app, &app_cfg);
    if (ae != PXL_SUCCESS) {
        fprintf(stderr, "pirr: backend init failed: %s\n",
                pxl_err_to_string(ae));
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

        /* Turn loop: wait for an event; a key press is one action, which
         * costs its time on the sim clock. */
        int next = 0;
        while (!next && pxl_app_advance_wait(&app)) {
            if (pxl_app_was_triggered(&app, PXL_KEYB_ESCAPE)) {
                quit = 1;
                break;
            }
            /* F11 fullscreen and F2 dev HUD never cost sim time; the
             * render picks up the new window size on the next frame. */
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
                    seed++;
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
                    a = pirr_context_action(&sim, PIRR_PLAYER_ID);
                } else if (pxl_app_was_triggered(&app, PXL_KEYB_E)) {
                    for (int i = 0; i < pl->n_inv; i++)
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
                    view.show_inv = !view.show_inv;   /* panel toggle, no sim */
                else if (pxl_app_was_triggered(&app, PXL_KEYB_SLASH))
                    view.show_help = !view.show_help; /* help toggle, no sim */
                else if (pxl_app_was_triggered(&app, PXL_KEYB_EQUAL) ||
                         pxl_app_was_triggered(&app, PXL_KEYB_KP_ADD)) {
                    if (view.zoom < PIRR_ZOOM_MAX)
                        view.zoom++;   /* + zoom in, no sim action */
                } else if (pxl_app_was_triggered(&app, PXL_KEYB_MINUS) ||
                           pxl_app_was_triggered(&app, PXL_KEYB_KP_SUBTRACT)) {
                    if (view.zoom > PIRR_ZOOM_MIN)
                        view.zoom--;   /* - zoom out, no sim action */
                }
                pirr_sim_step(&sim, a);
                pirr_render_face(&view, &a);
            }

            pxl_buf_t pb;
            if (pxl_backend_begin_frame(&pb) == PXL_SUCCESS) {
                pxl_canvas_t cnv;
                pxl_canvas_init(&cnv, &pb);
                /* opaque black */
                pxl_canvas_set_color(&cnv, PXL_ARGB(0xFF, 0, 0, 0));
                pxl_canvas_clear(&cnv);
                pirr_render_draw(&view, &sim, &cnv);
                (void)pxl_backend_end_frame();
            }
        }
    }

    pxl_app_deinit(&app);
    return 0;
}
