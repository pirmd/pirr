/* pirr-cli - deterministic command line over the pirr core (no rendering). */

#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pirr.h"
#include "replay.h"

/* Report checkpoint cadence: a hash is recorded every 64 steps. */
#define CHECKPOINT_EVERY 64

static pirr_world_buffers_t wbuf;
static pirr_metrics_scratch_t met_scr;
static pirr_action_t actions_buf[PIRR_ACTION_LOG_CAP_MAX];

static void
usage(const char *prog, FILE *out) {
    fprintf(out,
            "usage: %s [-h|--help] [--steps K] [--json]"
            " [--hash-only] [log]\n"
            "       %s dump K [log] | map K R [log]\n"
            "       %s stop COND [log]\n"
            "         COND: dead | tile = NAME | NEED < X\n"
            "         [log] '-' reads stdin; exit: 0 ok, 1 stop never,"
            " 2 usage, 3 log\n",
            prog, prog, prog);
}

/* Load the action log (path NULL = stdin); print the error and return
 * the exit code, 0 on success. */
static int
load_log(const char *prog, const char *log_path, pirr_action_log_t *log) {
    if (log_path && strcmp(log_path, "-") == 0)
        log_path = NULL;            /* "-" = stdin */
    const char *logname = log_path ? log_path : "<stdin>";
    const pirr_action_log_err_t lr =
        log_path ? pirr_action_log_load_path(log_path, log)
                 : pirr_action_log_load(stdin, log);
    if (lr == PIRR_ACTION_LOG_E_OPEN) {
        fprintf(stderr, "%s: cannot open action log %s\n", prog, logname);
        return 3;
    }
    if (lr == PIRR_ACTION_LOG_E_HEADER) {
        fprintf(stderr, "%s: %s: missing \"%s\" header\n",
                prog, logname, PIRR_ACTION_LOG_MAGIC);
        return 3;
    }
    if (lr == PIRR_ACTION_LOG_E_SEED) {
        fprintf(stderr, "%s: %s: no \"# seed N\" line\n", prog, logname);
        return 3;
    }
    if (lr == PIRR_ACTION_LOG_E_LINE) {
        fprintf(stderr, "%s: %s: malformed line: %s", prog, logname,
                log->err_line);
        return 3;
    }
    if (lr == PIRR_ACTION_LOG_E_CAP) {
        fprintf(stderr, "%s: action log too large\n", prog);
        return 3;
    }
    return 0;
}

/* Load the log into the shared action buffer and open a replay on it;
 * returns the exit code, 0 on success. */
static int
open_replay(const char *prog, const char *log_path,
            pirr_action_log_t *log, pirr_replay_t *rp) {
    log->actions = actions_buf;
    log->cap = PIRR_ACTION_LOG_CAP_MAX;
    const int lrc = load_log(prog, log_path, log);
    if (lrc)
        return lrc;
    pirr_replay_init(rp, log, log->seed);
    return 0;
}

static int
parse_long(const char *s, long lo, long hi, long *out) {
    char *end = NULL;
    const long v = strtol(s, &end, 0);
    if (end == s || *end != '\0' || v < lo || v > hi)
        return -1;
    *out = v;
    return 0;
}

/* Replay to step k; prints the range error and returns 2 when k > n. */
static int
step_to(const char *prog, pirr_replay_t *rp, long k) {
    if (k > rp->n) {
        fprintf(stderr, "%s: step %ld out of range [0..%ld]\n", prog, k,
                rp->n);
        return 2;
    }
    while (rp->step < k)
        pirr_replay_step(rp);
    return 0;
}

/* dump K [log]: state at step K, reached by plain forward replay. */
static int
cmd_dump(const char *prog, int argc, char **argv) {
    if (argc < 2 || argc > 3) {
        usage(prog, stderr);
        return 2;
    }
    long k;
    if (parse_long(argv[1], 0, LONG_MAX, &k)) {
        usage(prog, stderr);
        return 2;
    }
    pirr_action_log_t log;
    static pirr_replay_t rp;
    const int orc = open_replay(prog, argc == 3 ? argv[2] : NULL, &log, &rp);
    if (orc)
        return orc;
    const int src = step_to(prog, &rp, k);
    if (src)
        return src;
    pirr_replay_dump(&rp, stdout);
    return 0;
}

/* map K R [log]: ASCII map of radius R around the player at step K. */
static int
cmd_map(const char *prog, int argc, char **argv) {
    if (argc < 3 || argc > 4) {
        usage(prog, stderr);
        return 2;
    }
    long k, r;
    if (parse_long(argv[1], 0, LONG_MAX, &k) ||
        parse_long(argv[2], 0, 64, &r)) {
        usage(prog, stderr);
        return 2;
    }
    pirr_action_log_t log;
    static pirr_replay_t rp;
    const int orc = open_replay(prog, argc == 4 ? argv[3] : NULL, &log, &rp);
    if (orc)
        return orc;
    const int src = step_to(prog, &rp, k);
    if (src)
        return src;
    pirr_replay_map(&rp, (int)r, stdout);
    return 0;
}

/* Minimal stop-condition grammar: dead, tile = NAME, NEED < X. */
static int
parse_cond(const char *s, pirr_cond_t *c) {
    if (strcmp(s, "dead") == 0) {
        c->kind = PIRR_COND_DEAD;
        return 0;
    }
    if (strncmp(s, "tile = ", 7) == 0) {
        for (pirr_tile_kind_t t = 0; t < PIRR_TILE_COUNT; t++)
            if (strcmp(s + 7, pirr_tile_kind_name(t)) == 0) {
                c->kind = PIRR_COND_TILE_EQ;
                c->tile_kind = t;
                return 0;
            }
        return -1;
    }
    char w[16], op[4];
    float v;
    if (sscanf(s, "%15s %3s %f", w, op, &v) == 3 && strcmp(op, "<") == 0)
        for (int k = 0; k < PIRR_NEED_COUNT; k++)
            if (strcmp(w, pirr_need_name((pirr_need_t)k)) == 0) {
                c->kind = PIRR_COND_NEED_LT;
                c->need = k;
                c->thresh = v;
                return 0;
            }
    return -1;
}

/* stop COND [log]: replay until COND first holds; rc 0 = hit, 1 = never. */
static int
cmd_stop(const char *prog, int argc, char **argv) {
    if (argc < 2 || argc > 3) {
        usage(prog, stderr);
        return 2;
    }
    pirr_cond_t c = {0};
    if (parse_cond(argv[1], &c)) {
        fprintf(stderr, "%s: bad condition: %s\n", prog, argv[1]);
        fprintf(stderr, "  NEED:");
        for (int k = 0; k < PIRR_NEED_COUNT; k++)
            fprintf(stderr, " %s", pirr_need_name((pirr_need_t)k));
        fprintf(stderr, "; tile:");
        for (pirr_tile_kind_t t = 0; t < PIRR_TILE_COUNT; t++)
            fprintf(stderr, " %s", pirr_tile_kind_name(t));
        fprintf(stderr, "\n");
        return 2;
    }
    pirr_action_log_t log;
    static pirr_replay_t rp;
    const int orc = open_replay(prog, argc == 3 ? argv[2] : NULL, &log, &rp);
    if (orc)
        return orc;
    const long k = pirr_replay_first(&rp, &c);
    if (k < 0)
        printf("stop: never after %ld steps\n", rp.n);
    else
        printf("stop: step %ld hash %016" PRIx64 " cond '%s'\n", k,
               pirr_replay_hash(&rp), argv[1]);
    return k < 0 ? 1 : 0;
}

static void
write_summary(const pirr_report_t *rep) {
    const pirr_sim_t *sim = rep->sim;
    long counts[PIRR_TILE_COUNT] = {0};
    for (int i = 0; i < sim->world.tm.w * sim->world.tm.h; i++)
        counts[sim->world.tm.tiles[i].kind]++;
    printf("seed %" PRIu64 "\n", rep->seed);
    printf("steps %ld\n", rep->steps);
    printf("hash %016" PRIx64 "\n", rep->hash);
    for (pirr_tile_kind_t t = 0; t < PIRR_TILE_COUNT; t++)
        printf("%s %ld\n", pirr_tile_kind_name(t), counts[t]);
    printf("invariants entities_inside_window %s\n",
           rep->invariant_ok ? "ok" : "VIOLATED");
    printf("invariants clock_cost_sum %s\n",
           rep->clock_ok ? "ok" : "VIOLATED");
    printf("invariants needs_in_bounds %s\n",
           rep->needs_ok ? "ok" : "VIOLATED");
    printf("invariants needs_monotone %s\n",
           rep->needs_mono_ok ? "ok" : "VIOLATED");
    const pirr_entity_t *pl = &sim->ents.ents[PIRR_PLAYER_ID];
    assert(pl);
    printf("player dead %s\n", pl->dead ? "yes" : "no");
    if (pl->dead)
        printf("death cause %s\n", pirr_death_cause_name(pl->dead_cause));
}

/* CLI state filled by parse_args. */
typedef struct {
    long steps;                /* -1 = all */
    int hash_only;
    int report;               /* --json: JSON instead of the text summary */
    const char *log_path;      /* at most one positional */
} cli_cfg_t;

static int
bad_usage(const char *prog) {
    usage(prog, stderr);
    return 2;
}

/* Table-driven CLI parser, mirrors parse_args in src/app/main.c; pirr-cli
 * adds one positional (the action log).
 * Returns 0 ok, 1 help printed on stdout, 2 usage error. */
static int
parse_args(int argc, char **argv, const char *prog, cli_cfg_t *cfg) {
    enum { OPT_LONG = 'l', OPT_FLAG = 'f' };
    typedef struct {
        const char *name;
        int kind;               /* OPT_* */
        void *dst;
        long lo, hi;            /* OPT_LONG bounds */
    } opt_t;
    const opt_t opts[] = {
        { "-h", OPT_FLAG, NULL, 0, 0 },
        { "--help", OPT_FLAG, NULL, 0, 0 },
        { "--steps", OPT_LONG, &cfg->steps, -1, LONG_MAX },
        { "--json", OPT_FLAG, &cfg->report, 0, 0 },
        { "--hash-only", OPT_FLAG, &cfg->hash_only, 0, 0 },
    };
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const opt_t *o = NULL;
        for (size_t k = 0; k < sizeof opts / sizeof *opts; k++)
            if (strcmp(a, opts[k].name) == 0) {
                o = &opts[k];
                break;
            }
        if (!o) {
            if (a[0] == '-' && a[1] != '\0')
                return bad_usage(prog);     /* unknown option */
            if (cfg->log_path)
                return bad_usage(prog);     /* more than one positional */
            if (strcmp(a, "-") != 0)
                cfg->log_path = a;          /* "-" = stdin */
            continue;
        }
        if (o->kind == OPT_FLAG) {
            if (!o->dst) {
                usage(prog, stdout);        /* -h/--help */
                return 1;
            }
            *(int *)o->dst = 1;
        } else {
            if (i + 1 >= argc)
                return bad_usage(prog);     /* missing value */
            const char *v = argv[++i];
            char *end = NULL;
            const long n = strtol(v, &end, 0);
            if (end == v || *end != '\0' || n < o->lo || n > o->hi)
                return bad_usage(prog);
            *(long *)o->dst = n;
        }
    }
    return 0;
}

int
main(int argc, char **argv) {
    const char *slash = strrchr(argv[0], '/');
    const char *prog = slash ? slash + 1 : argv[0];

    if (argc >= 2 && argv[1][0] != '-') {
        if (strcmp(argv[1], "dump") == 0)
            return cmd_dump(prog, argc - 1, argv + 1);
        if (strcmp(argv[1], "map") == 0)
            return cmd_map(prog, argc - 1, argv + 1);
        if (strcmp(argv[1], "stop") == 0)
            return cmd_stop(prog, argc - 1, argv + 1);
        /* any other bare word is the action log positional */
    }

    cli_cfg_t cfg = { .steps = -1 };
    const int prc = parse_args(argc, argv, prog, &cfg);
    if (prc == 1)
        return 0;               /* -h/--help printed on stdout */
    if (prc != 0)
        return 2;
    if (cfg.hash_only && cfg.report) {
        fprintf(stderr, "%s: --hash-only and --json are mutually"
                " exclusive\n", prog);
        return 2;
    }

    pirr_action_log_t log = { .actions = actions_buf,
                              .cap = PIRR_ACTION_LOG_CAP_MAX };
    const int lrc = load_log(prog, cfg.log_path, &log);
    if (lrc)
        return lrc;
    const long n_actions = (long)log.n;

    long limit = (cfg.steps < 0 || cfg.steps > n_actions) ? n_actions
                                                         : cfg.steps;

    pirr_sim_t sim;
    pirr_sim_init(&sim, log.seed, &wbuf);

    static uint64_t cp_hash[PIRR_ACTION_LOG_CAP_MAX / CHECKPOINT_EVERY + 2];
    static long    cp_step[PIRR_ACTION_LOG_CAP_MAX / CHECKPOINT_EVERY + 2];
    int n_cp = 0;
    cp_step[n_cp] = 0;
    cp_hash[n_cp] = pirr_sim_hash(&sim);
    n_cp++;

    /* Debug invariants folded per step by the core (pirr_sim_check_step);
     * sum of the effective advances = clock advance. */
    const uint64_t clock0 = sim.turn;
    uint64_t cost_sum = 0;
    pirr_sim_step_check_t step = { 1, 1, 1, 1 };
    for (long i = 0; i < limit; i++) {
        const uint64_t prev = sim.turn;
        float prev_needs[PIRR_MAX_ENTITIES * PIRR_NEED_COUNT];
        pirr_sim_capture_needs(&sim, prev_needs);
        pirr_sim_step(&sim, log.actions[i]);
        pirr_sim_check_step(&sim, &log.actions[i], prev, prev_needs,
                            &cost_sum, &step);
        if ((i + 1) % CHECKPOINT_EVERY == 0) {
            cp_step[n_cp] = (long)(i + 1);
            cp_hash[n_cp] = pirr_sim_hash(&sim);
            n_cp++;
        }
    }
    const int invariant_ok = step.cost_ok && step.entities_ok;
    uint64_t hash = pirr_sim_hash(&sim);
    cp_step[n_cp] = limit;
    cp_hash[n_cp] = hash;
    n_cp++;
    const int clock_ok = sim.turn == clock0 + cost_sum;

    if (cfg.hash_only) {
        printf("%016" PRIx64 "\n", hash);
        return 0;
    }

    pirr_report_t rep = { .sim = &sim, .seed = log.seed, .steps = limit,
                          .hash = hash, .cp_hash = cp_hash, .cp_step = cp_step,
                          .n_cp = n_cp, .invariant_ok = invariant_ok,
                          .clock_ok = clock_ok, .needs_ok = step.needs_ok,
                          .needs_mono_ok = step.needs_mono_ok };
    if (cfg.report) {
        /* Window metrics only on request: they cost a window survey. */
        pirr_metrics_t met;
        pirr_world_metrics(&sim.world, &met, &met_scr);
        rep.met = &met;
        rep.cred_ok = pirr_metrics_plausible(&met);
        const pirr_entity_t *pl = &sim.ents.ents[PIRR_PLAYER_ID];
        rep.in_largest = pirr_metrics_in_largest(&sim.world, &met, &met_scr,
                                                 pl->base.x, pl->base.y);
        pirr_replay_report_json(&rep, stdout);
        return 0;
    }
    write_summary(&rep);
    return 0;
}
