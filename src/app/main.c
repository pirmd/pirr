/* pirr - game binary: pxl window, input -> actions -> sim.
 *
 * pirr [-h|--help] [--seed N] [--width W --height H]
 *                                    interactive window
 * pirr [--seed N] --log J --frames K --shots-dir D     offscreen replay:
 *   K evenly spaced P6 PPM frames, no display needed. The seed comes
 *   from --seed or the log's "# seed N" (both, with different values,
 *   is an error), like pirr-cli.
 *
 * Without --seed the game starts on seed 1 (same default as pirr-cli), no
 * terminal prompt. The window defaults to PIRR_WIN_W x PIRR_WIN_H (960x720);
 * --width/--height override it and F11 toggles fullscreen (the render
 * follows the actual canvas size). F2 toggles the dev HUD, ? the help
 * overlay, +/- zoom the view (1..4). On death the
 * death screen offers r (replay the same seed), n (next seed, no prompt)
 * and escape (quit).
 *
 * -h/--help: usage on stdout, exit 0; unknown argument or invalid value:
 * usage on stderr, exit 2. Shots mode: 0 ok, 1 write error, 3 action log
 * error.
 */

#define _POSIX_C_SOURCE 200809L   /* mkdir, sys/stat.h */

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "pxl.h"

#include "pirr.h"
#include "replay.h"
#include "render.h"

/* UX config: CLI defaults and bounds. Window size is in render.h, tile and
 * sprite geometry in tiles.h/sprite.h, colors in palette.h. */
#define PIRR_WIN_MIN       320
#define PIRR_WIN_MAX       7680
#define PIRR_ZOOM_MIN      1
#define PIRR_ZOOM_MAX      4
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
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    int rc = pxl_buf_write_ppm(&pb, f);
    fclose(f);
    return rc;
}

/* Offscreen replay of an action log: capture `frames` PPM shots evenly
 * spaced over the action sequence, the last being the final state. The
 * log defaults to stdin, like pirr-cli; the seed merges like pirr-cli
 * too (--seed or the log's "# seed N", conflict is an error). */
static int
shots_main(const char *prog, int have_seed, uint64_t seed,
           const char *log_path, long frames, const char *dir) {
    const char *jname = log_path ? log_path : "<stdin>";
    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log = { .actions = actions, .cap = PIRR_ACTION_LOG_CAP_MAX };
    const pirr_action_log_err_t lr =
        log_path ? pirr_action_log_load_path(log_path, &log)
                 : pirr_action_log_load(stdin, &log);
    if (lr == PIRR_ACTION_LOG_E_OPEN) {
        fprintf(stderr, "%s: cannot open action log %s\n", prog, jname);
        return 3;
    }
    if (lr == PIRR_ACTION_LOG_E_HEADER) {
        fprintf(stderr, "%s: %s: missing \"%s\" header\n", prog, jname,
                PIRR_ACTION_LOG_MAGIC);
        return 3;
    }
    if (lr == PIRR_ACTION_LOG_E_LINE) {
        fprintf(stderr, "%s: %s: malformed line: %s", prog, jname,
                log.err_line);
        return 3;
    }
    if (lr == PIRR_ACTION_LOG_E_CAP) {
        fprintf(stderr, "%s: action log too large\n", prog);
        return 3;
    }
    if (log.have_seed) {
        if (have_seed && seed != log.seed) {
            fprintf(stderr, "%s: --seed %" PRIu64 " conflicts with action log"
                    " \"# seed %" PRIu64 "\"\n", prog, seed, log.seed);
            return 3;
        }
        seed = log.seed;
        have_seed = 1;
    }
    if (!have_seed) {
        fprintf(stderr, "%s: no seed: pass --seed N or use a log with a"
                " \"# seed N\" line\n", prog);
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

    /* linear shots: no snapshots, the shared replay engine applies the log
     * exactly like pirr-cli does */
    static pirr_replay_t j;
    if (pirr_replay_open(&j, &log, seed, 0)) {
        fprintf(stderr, "%s: replay init failure\n", prog);
        return 2;
    }
    static pirr_render_t view;
    pirr_render_init(&view, &j.sim);

    for (long k = 0; k < frames; k++) {
        const long target = n > 0 ? (k + 1) * n / frames : 0;
        while (j.pos < target) {
            pirr_replay_step(&j);
            const pirr_action_t *a = &j.acts[j.pos - 1];
            if (a->kind == PIRR_ACT_MOVE && a->dx != 0)
                view.facing = a->dx > 0 ? 1 : -1;
        }
        if (capture(&view, &j.sim, dir, (int)k) != 0) {
            fprintf(stderr, "%s: cannot write shot %ld in %s\n", prog, k, dir);
            pirr_replay_close(&j);
            return 1;
        }
    }
    pirr_replay_close(&j);
    return 0;
}

static void
usage(const char *prog, FILE *out) {
    fprintf(out,
            "usage: %s [-h|--help] [--seed N] [--width W] [--height H]"
            " [--log FILE] [--frames K] [--shots-dir DIR]\n"
            "  interactive: window %dx%d by default, seed %u without --seed,"
            " F11 fullscreen, F2 dev HUD, ? help\n",
            prog, PIRR_WIN_W, PIRR_WIN_H, PIRR_SEED_DEFAULT);
}

/* CLI state filled by parse_args. */
typedef struct {
    uint64_t seed;
    int have_seed;             /* --seed was given */
    const char *log_path;
    const char *shots_dir;
    long frames;
    long win_w, win_h;
} cli_cfg_t;

static int
bad_usage(const char *prog) {
    usage(prog, stderr);
    return 2;
}

/* Parse argv into cfg, one table row per option. Returns 0 to continue,
 * 1 when -h/--help was printed, 2 on a usage error. Numeric values must
 * parse fully and stay within their row bounds. */
static int
parse_args(int argc, char **argv, const char *prog, cli_cfg_t *cfg) {
    enum { OPT_U64 = 'u', OPT_LONG = 'l', OPT_STR = 's', OPT_FLAG = 'f' };
    typedef struct {
        const char *name;
        int kind;               /* OPT_* */
        void *dst;
        int *flag;              /* set to 1 when the option is given */
        long lo, hi;            /* OPT_LONG bounds */
    } opt_t;
    const opt_t opts[] = {
        { "-h", OPT_FLAG, NULL, NULL, 0, 0 },     { "--help", OPT_FLAG, NULL, NULL, 0, 0 },
        { "--seed", OPT_U64, &cfg->seed, &cfg->have_seed, 0, 0 },
        { "--width", OPT_LONG, &cfg->win_w, NULL, PIRR_WIN_MIN, PIRR_WIN_MAX },
        { "--height", OPT_LONG, &cfg->win_h, NULL, PIRR_WIN_MIN, PIRR_WIN_MAX },
        { "--log", OPT_STR, &cfg->log_path, NULL, 0, 0 },
        { "--frames", OPT_LONG, &cfg->frames, NULL, 1, LONG_MAX },
        { "--shots-dir", OPT_STR, &cfg->shots_dir, NULL, 0, 0 },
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
        const char *v = argv[++i];
        char *end = NULL;
        if (o->kind == OPT_STR)
            *(const char **)o->dst = v;
        else if (o->kind == OPT_U64) {
            const uint64_t n = strtoull(v, &end, 0);
            if (end == v || *end != '\0')
                return bad_usage(prog);
            *(uint64_t *)o->dst = n;
        } else {
            const long n = strtol(v, &end, 0);
            if (end == v || *end != '\0' || n < o->lo || n > o->hi)
                return bad_usage(prog);
            *(long *)o->dst = n;
        }
        if (o->flag)
            *o->flag = 1;
    }
    return 0;
}

int
main(int argc, char **argv) {
    /* Program name for the usage line: basename of argv[0]. */
    const char *slash = strrchr(argv[0], '/');
    const char *prog = slash ? slash + 1 : argv[0];

    /* Defaults match pirr-cli: seed 1, no prompt without --seed. */
    cli_cfg_t cfg = { .seed = PIRR_SEED_DEFAULT, .frames = 8,
                      .win_w = PIRR_WIN_W, .win_h = PIRR_WIN_H };
    const int prc = parse_args(argc, argv, prog, &cfg);
    if (prc == 1)
        return 0;               /* -h/--help printed on stdout */
    if (prc != 0)
        return 2;

    if (cfg.shots_dir)
        return shots_main(prog, cfg.have_seed, cfg.seed, cfg.log_path,
                          cfg.frames, cfg.shots_dir);

    pxl_app_cfg_t app_cfg = {
        .title = "pirr",
        .width = (int)cfg.win_w,
        .height = (int)cfg.win_h,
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
        pirr_sim_init(&sim, cfg.seed, &wbuf);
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
                    cfg.seed++;   /* new seed without prompt */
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
                if (a.kind == PIRR_ACT_MOVE && a.dx != 0)
                    view.facing = a.dx > 0 ? 1 : -1;   /* app-side facing */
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
