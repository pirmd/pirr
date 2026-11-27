/* pirr - game binary: pxl window, input -> actions -> sim.
 *
 * pirr [-h|--help] [--seed N]                          interactive window
 * pirr --seed N --journal J --frames K --shots-dir D   offscreen replay:
 *   K evenly spaced P6 PPM frames, no display needed
 *
 * Interactive mode asks the seed on the terminal when --seed is omitted.
 * On death the death screen offers r (replay the same seed), n (prompt a
 * new seed) and escape (quit).
 *
 * -h/--help: usage on stdout, exit 0; unknown argument: usage on stderr,
 * exit 2. Shots mode: 0 ok, 1 write error, 3 journal error.
 */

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

#define MAX_ACTIONS (1 << 20)

static rlk_tile_t       tile_buf[PIRR_WINDOW_W * PIRR_WINDOW_H];
static pirr_tile_vals_t vals_buf[PIRR_WINDOW_W * PIRR_WINDOW_H];
static pirr_chunk_rec_t sum_buf[PIRR_SUM_CAP];

static pxl_t fb[PIRR_WIN_W * PIRR_WIN_H];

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

/* Offscreen replay of a journal: capture `frames` PPM shots evenly spaced
 * over the action sequence, the last being the final state. The journal
 * defaults to stdin, like headless. */
static int
shots_main(const char *prog, uint64_t seed, const char *journal_path,
           long frames, const char *dir) {
    const char *jname = journal_path ? journal_path : "<stdin>";
    FILE *f = journal_path ? fopen(journal_path, "r") : stdin;
    if (!f) {
        fprintf(stderr, "%s: cannot open journal %s\n", prog, jname);
        return 3;
    }
    char line[256];
    if (!fgets(line, sizeof(line), f) || !pirr_action_check_header(line)) {
        fprintf(stderr, "%s: %s: missing \"%s\" header\n", prog, jname,
                PIRR_JOURNAL_MAGIC);
        fclose(f);
        return 3;
    }
    static pirr_action_t actions[MAX_ACTIONS];
    long n = 0;
    while (fgets(line, sizeof(line), f)) {
        pirr_action_t a;
        int r = pirr_action_parse(line, &a);
        if (r < 0) {
            fprintf(stderr, "%s: %s: malformed line: %s", prog, jname, line);
            fclose(f);
            return 3;
        }
        if (r == 1) {
            if (n >= MAX_ACTIONS) {
                fprintf(stderr, "%s: journal too large\n", prog);
                fclose(f);
                return 3;
            }
            actions[n++] = a;
        }
    }
    fclose(f);

    if (mkdir(dir, 0777) != 0 && errno != EEXIST) {
        fprintf(stderr, "%s: cannot create %s: %s\n", prog, dir,
                strerror(errno));
        return 1;
    }
    if (frames < 1)
        frames = 1;
    if (n == 0)
        frames = 1;          /* empty journal: capture the initial state */
    else if (frames > n)
        frames = n;

    pirr_sim_t sim;
    pirr_sim_init(&sim, seed, tile_buf, vals_buf, sum_buf);
    static pirr_render_t view;
    pirr_render_init(&view, &sim);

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
            "usage: %s [-h|--help] [--seed N] [--journal FILE] [--frames K]"
            " [--shots-dir DIR]\n", prog);
}

/* Seed prompt on the terminal: interactive launch without --seed, or a
 * new game after death. Empty input keeps the default 1. */
static uint64_t
prompt_seed(void) {
    char line[64];
    printf("Graine [1] : ");
    fflush(stdout);
    if (!fgets(line, sizeof line, stdin))
        return 1;
    char *end = NULL;
    const unsigned long long v = strtoull(line, &end, 0);
    if (end == line)
        return 1;
    return (uint64_t)v;
}

int
main(int argc, char **argv) {
    /* Program name for the title and usage line: basename of argv[0]
     * (ICCCM window instance-name convention). */
    const char *slash = strrchr(argv[0], '/');
    const char *prog = slash ? slash + 1 : argv[0];

    uint64_t seed = 1;
    int have_seed = 0;
    const char *journal_path = NULL;
    const char *shots_dir = NULL;
    long frames = 8;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            usage(prog, stdout);
            return 0;
        } else if (strcmp(a, "--seed") == 0 && i + 1 < argc) {
            seed = strtoull(argv[++i], NULL, 0);
            have_seed = 1;
        } else if (strcmp(a, "--journal") == 0 && i + 1 < argc) {
            journal_path = argv[++i];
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
        return shots_main(prog, seed, journal_path, frames, shots_dir);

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

    /* One life per outer iteration: after death the death screen offers
     * r (same seed) or n (new seed, prompted); escape quits. */
    int quit = 0;
    while (!quit) {
        if (!have_seed)
            seed = prompt_seed();
        static pirr_sim_t sim;
        pirr_sim_init(&sim, seed, tile_buf, vals_buf, sum_buf);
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
            pirr_entity_t *pl = pirr_entity_get(&sim.ents, PIRR_PLAYER_ID);
            assert(pl);
            if (pl->dead) {
                /* death screen: menu keys only, no sim action */
                if (pxl_app_was_triggered(&app, PXL_KEYB_R))
                    next = 1;
                else if (pxl_app_was_triggered(&app, PXL_KEYB_N)) {
                    seed = prompt_seed();
                    have_seed = 1;
                    next = 1;
                }
            } else {
                pirr_action_t a = PIRR_ACTION_NONE;
                if (pxl_app_was_triggered(&app, PXL_KEYB_UP))
                    a = (pirr_action_t){ .kind = PIRR_ACT_MOVE, .dx = 0, .dy = -1 };
                else if (pxl_app_was_triggered(&app, PXL_KEYB_DOWN))
                    a = (pirr_action_t){ .kind = PIRR_ACT_MOVE, .dx = 0, .dy = 1 };
                else if (pxl_app_was_triggered(&app, PXL_KEYB_RIGHT))
                    a = (pirr_action_t){ .kind = PIRR_ACT_MOVE, .dx = 1, .dy = 0 };
                else if (pxl_app_was_triggered(&app, PXL_KEYB_LEFT))
                    a = (pirr_action_t){ .kind = PIRR_ACT_MOVE, .dx = -1, .dy = 0 };
                else if (pxl_app_was_triggered(&app, PXL_KEYB_SPACE))
                    a = PIRR_ACTION_WAIT;
                else if (pxl_app_was_triggered(&app, PXL_KEYB_P))
                    a = PIRR_ACTION_PLACE;
                else if (pxl_app_was_triggered(&app, PXL_KEYB_F)) {
                    /* contextual: drink at water, cut forest, take pickables */
                    if (pirr_tile_water_adjacent(&sim.world, pl->base.x,
                                                 pl->base.y))
                        a = PIRR_ACTION_DRINK;
                    else {
                        const rlk_tile_t *t =
                            pirr_world_tile(&sim.world, pl->base.x, pl->base.y);
                        pirr_item_t y[PIRR_INV_CAP];
                        if (t && t->type == PIRR_TILE_FOREST)
                            a = PIRR_ACTION_CUT;
                        else if (pirr_tile_yield(&sim.world, pl->base.x,
                                                 pl->base.y,
                                                 y, PIRR_INV_CAP) > 0)
                            a = PIRR_ACTION_TAKE;
                    }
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
