/* pirr-cli - deterministic CLI over the pirr core (no rendering).
 * Full flag list (doc/devel.md summarizes the common ones):
 *   pirr-cli [-h|--help] [--seed N] [--steps K] [--report-json out.json|-]
 *             [--report-csv out.csv|-] [--windows K] [--hash-only]
 *             [--load in.bin] [--save out.bin] [log]
 *
 * The seed comes from --seed or a "# seed N" action log comment; giving
 * both with different values is a usage error. The action log is the
 * single optional positional, read from stdin when omitted. --load restores
 * a --save file right after init (the seed must match), the log is then
 * applied on top; --save writes the final state. --report-json writes a
 * "pirr-report v5" JSON (hash, checkpoints, invariants, credibility_ok,
 * window metrics); "-" writes it to stdout.
 *
 * -h/--help: usage on stdout, exit 0; unknown option or second positional:
 * usage on stderr, exit 2. Exit codes: 0 ok, 2 usage, 3 action log,
 * 4 save/load. --hash-only prints only the 16-hex-digit state hash.
 *
 * Subcommands (pure-log ones never run the sim):
 *   pirr-cli verify [log]    seek-vs-direct hash check over the replay engine
 *   pirr-cli dump K [log]    state at step K (position, tile, needs, ...)
 *   pirr-cli map K R [log]   ASCII map radius R around the player at step K
 *   pirr-cli stop COND [log] replay until COND first holds (rc 1 if never)
 *   pirr-cli bisect COND [log] first step where COND holds, O(log n) seeks
 *   pirr-cli fork K IN OUT [ACT...]  new log = IN[0..K) + ACT... (IN read-only)
 *     COND: dead | hash != H | tile = NAME | NEED < X
 */

#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pirr.h"
#include "replay.h"

#define CHECKPOINT_EVERY 64
#define SURVEY_STRIDE 512   /* tile spacing between surveyed windows */

static pirr_world_buffers_t wbuf;
static pirr_metrics_scratch_t met_scr;

static void
usage(const char *prog, FILE *out) {
    fprintf(out,
            "usage: %s [-h|--help] [--seed N] [--steps K] [--report-json out.json]"
            " [--report-csv out.csv] [--windows K] [--hash-only]"
            " [--load in.bin] [--save out.bin] [log]\n"
            "       %s verify [log]\n"
            "       %s dump K [log] | map K R [log]\n"
            "       %s stop COND [log] | bisect COND [log]\n"
            "       %s fork K IN OUT [ACT...]\n"
            "         COND: dead | hash != H | tile = NAME | NEED < X\n",
            prog, prog, prog, prog, prog);
}

static const char *
type_name(uint8_t t) {
    const char *n = pirr_tile_name(t);
    return n ? n : "?";
}

/* Load the action log (path NULL = stdin); on error print the message and
 * return the exit code, else return 0. */
static int
load_log(const char *prog, const char *log_path, pirr_action_log_t *log) {
    const char *jname = log_path ? log_path : "<stdin>";
    const pirr_alog_err_t lr = pirr_action_log_load_path(log_path, log);
    if (lr == PIRR_ALOG_E_OPEN) {
        fprintf(stderr, "%s: cannot open action log %s\n", prog, jname);
        return 3;
    }
    if (lr == PIRR_ALOG_E_HEADER) {
        fprintf(stderr, "%s: %s: missing \"%s\" header\n",
                prog, jname, PIRR_ACTION_LOG_MAGIC);
        return 3;
    }
    if (lr == PIRR_ALOG_E_LINE) {
        fprintf(stderr, "%s: %s: malformed line: %s", prog, jname,
                log->err_line);
        return 3;
    }
    if (lr == PIRR_ALOG_E_CAP) {
        fprintf(stderr, "%s: action log too large\n", prog);
        return 3;
    }
    return 0;
}

static int open_log_replay(const char *prog, const char *log_path,
                            pirr_action_t *acts, pirr_action_log_t *log,
                            pirr_replay_t *j);

/* verify [log]: forward replay recording the hash at every replay
 * checkpoint, then seek back to each checkpoint from the snapshots and
 * compare -- the state at step K must not depend on the path taken to K.
 * Exit 0 ok, 1 mismatch, 2 usage, 3 log error. */
static int
verify_main(const char *prog, int argc, char **argv) {
    if (argc > 2) {
        usage(prog, stderr);
        return 2;
    }
    const char *log_path = argc == 2 ? argv[1] : NULL;

    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log = { .actions = actions, .cap = PIRR_ACTION_LOG_CAP_MAX };
    pirr_replay_t j;
    const int orc = open_log_replay(prog, log_path, actions, &log, &j);
    if (orc)
        return orc;

    static uint64_t want[PIRR_ACTION_LOG_CAP_MAX / PIRR_REPLAY_CHECKPOINT + 2];
    static long at[PIRR_ACTION_LOG_CAP_MAX / PIRR_REPLAY_CHECKPOINT + 2];
    int n_chk = 0;
    want[n_chk] = pirr_replay_hash(&j);
    at[n_chk] = 0;
    n_chk++;
    while (j.pos < j.n) {
        pirr_replay_step(&j);
        if (j.pos % PIRR_REPLAY_CHECKPOINT == 0 || j.pos == j.n) {
            want[n_chk] = pirr_replay_hash(&j);
            at[n_chk] = j.pos;
            n_chk++;
        }
    }

    int ok = 1;
    for (int i = n_chk - 1; i >= 0 && ok; i--) {
        const uint64_t got = pirr_replay_hash_at(&j, at[i]);
        if (got != want[i]) {
            printf("verify FAIL: step %ld: seek hash %016" PRIx64
                   " != direct %016" PRIx64 "\n", at[i], got, want[i]);
            ok = 0;
        }
    }
    if (ok && pirr_replay_hash_at(&j, (long)log.n) != want[n_chk - 1]) {
        printf("verify FAIL: forward seek to %ld\n", (long)log.n);
        ok = 0;
    }
    pirr_replay_close(&j);
    if (ok)
        printf("verify OK: %d checkpoints over %ld actions, final hash %016"
               PRIx64 "\n", n_chk, (long)log.n, want[n_chk - 1]);
    return ok ? 0 : 1;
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

/* Load the log and open a replay on it; returns an exit code or 0. */
static int
open_log_replay(const char *prog, const char *log_path,
                 pirr_action_t *acts, pirr_action_log_t *log,
                 pirr_replay_t *j) {
    const int lrc = load_log(prog, log_path, log);
    if (lrc)
        return lrc;
    if (!log->have_seed) {
        usage(prog, stderr);
        return 2;
    }
    if (pirr_replay_open(j, log, log->seed)) {
        fprintf(stderr, "%s: cannot snapshot the initial state\n", prog);
        return 3;
    }
    (void)acts;
    return 0;
}

/* dump K [log]: state at step K (seeks through the replay snapshots). */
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
    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log = { .actions = actions, .cap = PIRR_ACTION_LOG_CAP_MAX };
    pirr_replay_t j;
    const int orc = open_log_replay(prog, argc == 3 ? argv[2] : NULL,
                                     actions, &log, &j);
    if (orc)
        return orc;
    if (pirr_replay_seek(&j, k)) {
        fprintf(stderr, "%s: step %ld out of range [0..%ld]\n", prog, k,
                (long)log.n);
        pirr_replay_close(&j);
        return 2;
    }
    pirr_replay_dump(&j, stdout);
    pirr_replay_close(&j);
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
    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log = { .actions = actions, .cap = PIRR_ACTION_LOG_CAP_MAX };
    pirr_replay_t j;
    const int orc = open_log_replay(prog, argc == 4 ? argv[3] : NULL,
                                     actions, &log, &j);
    if (orc)
        return orc;
    if (pirr_replay_seek(&j, k)) {
        fprintf(stderr, "%s: step %ld out of range [0..%ld]\n", prog, k,
                (long)log.n);
        pirr_replay_close(&j);
        return 2;
    }
    pirr_replay_map(&j, (int)r, stdout);
    pirr_replay_close(&j);
    return 0;
}

/* Minimal stop-condition grammar: "dead", "hash != H", "tile = NAME",
 * "NEED < X" (NEED in thirst/hunger/warmth/fatigue). */
static int
parse_cond(const char *s, pirr_cond_t *c) {
    memset(c, 0, sizeof *c);
    if (strcmp(s, "dead") == 0) {
        c->kind = PIRR_COND_DEAD;
        return 0;
    }
    if (strncmp(s, "hash != ", 8) == 0) {
        char *end = NULL;
        const uint64_t h = strtoull(s + 8, &end, 0);
        if (end == s + 8 || *end != '\0')
            return -1;
        c->kind = PIRR_COND_HASH_NE;
        c->hash = h;
        return 0;
    }
    if (strncmp(s, "tile = ", 7) == 0) {
        for (int t = 0; t < PIRR_TILE_COUNT; t++)
            if (strcmp(s + 7, pirr_tile_name((uint8_t)t)) == 0) {
                c->kind = PIRR_COND_TILE_EQ;
                c->tile = (uint8_t)t;
                return 0;
            }
        return -1;
    }
    char w[16], op[4];
    float v;
    if (sscanf(s, "%15s %3s %f", w, op, &v) == 3 && strcmp(op, "<") == 0)
        for (int k = 0; k < PIRR_NEED_COUNT; k++)
            if (strcmp(w, pirr_need_name(k)) == 0) {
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
    pirr_cond_t c;
    if (parse_cond(argv[1], &c)) {
        fprintf(stderr, "%s: bad condition: %s\n", prog, argv[1]);
        return 2;
    }
    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log = { .actions = actions, .cap = PIRR_ACTION_LOG_CAP_MAX };
    pirr_replay_t j;
    const int orc = open_log_replay(prog, argc == 3 ? argv[2] : NULL,
                                     actions, &log, &j);
    if (orc)
        return orc;
    int hit = pirr_cond_holds(&j, &c);
    while (j.pos < j.n && !hit) {
        pirr_replay_step(&j);
        hit = pirr_cond_holds(&j, &c);
    }
    if (hit)
        printf("stop: step %ld hash %016" PRIx64 " cond '%s'\n", j.pos,
               pirr_replay_hash(&j), argv[1]);
    else
        printf("stop: never after %ld steps\n", (long)log.n);
    pirr_replay_close(&j);
    return hit ? 0 : 1;
}

/* bisect COND [log]: first step where COND holds, by binary search over
 * replay seeks. rc 0 = found, 1 = never. */
static int
cmd_bisect(const char *prog, int argc, char **argv) {
    if (argc < 2 || argc > 3) {
        usage(prog, stderr);
        return 2;
    }
    pirr_cond_t c;
    if (parse_cond(argv[1], &c)) {
        fprintf(stderr, "%s: bad condition: %s\n", prog, argv[1]);
        return 2;
    }
    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log = { .actions = actions, .cap = PIRR_ACTION_LOG_CAP_MAX };
    pirr_replay_t j;
    const int orc = open_log_replay(prog, argc == 3 ? argv[2] : NULL,
                                     actions, &log, &j);
    if (orc)
        return orc;
    const long k = pirr_replay_first(&j, &c);
    if (k < 0)
        printf("bisect: never in [0..%ld]\n", (long)log.n);
    else
        printf("bisect: first step %ld hash %016" PRIx64 " cond '%s'\n", k,
               pirr_replay_hash(&j), argv[1]);
    pirr_replay_close(&j);
    return k < 0 ? 1 : 0;
}

/* fork K IN OUT [ACT...]: write a new log = IN truncated at K + ACT...
 * ("wait", "move N", "drink", ...). IN is opened read-only, never mutated;
 * the fork is an ordinary v9 log any consumer can replay. */
static int
cmd_fork(const char *prog, int argc, char **argv) {
    if (argc < 4) {
        usage(prog, stderr);
        return 2;
    }
    long k;
    if (parse_long(argv[1], 0, LONG_MAX, &k)) {
        usage(prog, stderr);
        return 2;
    }
    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log = { .actions = actions, .cap = PIRR_ACTION_LOG_CAP_MAX };
    const int lrc = load_log(prog, argv[2], &log);
    if (lrc)
        return lrc;
    if (k > (long)log.n) {
        fprintf(stderr, "%s: step %ld out of range [0..%ld]\n", prog, k,
                (long)log.n);
        return 2;
    }
    pirr_action_t extra[PIRR_ACTION_LOG_CAP_MAX];
    const int n_extra = argc - 4;
    for (int i = 0; i < n_extra; i++) {
        if (pirr_action_log_parse(argv[4 + i], &extra[i]) != 1) {
            fprintf(stderr, "%s: bad action: %s\n", prog, argv[4 + i]);
            return 2;
        }
    }
    FILE *out = stdout;
    int close_out = 0;
    if (strcmp(argv[3], "-") != 0) {
        out = fopen(argv[3], "w");
        if (!out) {
            fprintf(stderr, "%s: cannot write %s\n", prog, argv[3]);
            return 3;
        }
        close_out = 1;
    }
    const int frc = pirr_action_log_fork(&log, k, extra, (size_t)n_extra, out);
    const int cerr = close_out ? fclose(out) : 0;
    if (frc || cerr) {
        fprintf(stderr, "%s: write error on %s\n", prog, argv[3]);
        return 3;
    }
    if (close_out)
        printf("fork: %s = %ld + %d actions, seed %s%" PRIu64 "\n", argv[3], k,
               n_extra, log.have_seed ? "" : "(none) ", log.seed);
    return 0;
}

static int
entities_inside_window(const pirr_sim_t *sim) {
    for (int i = 0; i < sim->ents.n; i++) {
        const pirr_entity_t *e = &sim->ents.ents[i];
        if (!rlk_tilemap_get(&sim->world.tm, e->base.x, e->base.y))
            return 0;
    }
    return 1;
}

/* Needs stay in [0,1]. (They may rise: drink/eat restore thirst/hunger.) */
static int
needs_in_bounds(const pirr_sim_t *sim) {
    int ok = 1;
    for (int i = 0; i < sim->ents.n; i++) {
        const pirr_needs_t *nd = &sim->ents.ents[i].needs;
        for (int k = 0; k < PIRR_NEED_COUNT; k++)
            if (!(nd->v[k] >= 0.0f && nd->v[k] <= 1.0f))
                ok = 0;
    }
    return ok;
}



/* Everything the report writers need from one replayed run. */
typedef struct {
    pirr_sim_t *sim;          /* non-const: the csv writer re-syncs windows */
    uint64_t seed;
    long limit;
    uint64_t hash;
    const uint64_t *cp_hash;  /* checkpoints */
    const long *cp_step;
    int n_cp;
    int invariant_ok, clock_ok, needs_ok;
    int cred_ok, in_largest;
    pirr_metrics_t *met;   /* non-const: the csv writer recomputes into it */
} report_t;

/* Per-window worldgen metrics as CSV: one line per surveyed window, a
 * side x side grid around the spawn, SURVEY_STRIDE tiles apart; window 0
 * is the spawn window. "-" writes to stdout. The column order is
 * duplicated in fuzz/fuzz-credibility.sh. Returns 0, or 2 on write error. */
static int
write_report_csv(const char *prog, report_t *rep, const char *csv_path,
                 int windows) {
    FILE *c = stdout;
    int owned = 0;
    if (strcmp(csv_path, "-") != 0) {
        c = fopen(csv_path, "w");
        owned = 1;
    }
    if (!c) {
        fprintf(stderr, "%s: cannot write report %s\n", prog, csv_path);
        return 2;
    }
    fprintf(c, "seed,win,water_frac,land_frac,entropy,edge_frac,"
               "pair_entropy,n_patches,speckle_tiles,"
               "moran_alt,moran_hum,moran_tmp,moran_fert,"
               "alt_min,alt_max,alt_mean,hum_min,hum_max,hum_mean,"
               "tmp_min,tmp_max,tmp_mean,fert_min,fert_max,fert_mean,"
               "n_comp,largest,center_in_largest\n");
    int sx = 0, sy = 0;
    (void)pirr_world_spawn(&rep->sim->world, &sx, &sy);
    int side = 1;
    while (side * side < windows)
        side++;
    for (int k = 0; k < windows; k++) {
        const int dx = (k % side - side / 2) * SURVEY_STRIDE;
        const int dy = (k / side - side / 2) * SURVEY_STRIDE;
        pirr_world_sync(&rep->sim->world, sx + dx, sy + dy, 0);
        pirr_world_metrics(&rep->sim->world, rep->met, &met_scr);
        const int ci = rlk_tilemap_index(&rep->sim->world.tm, sx + dx, sy + dy);
        const int cin =
            ci >= 0 && met_scr.labels[ci] == rep->met->largest_label;
        fprintf(c, "%" PRIu64 ",%d,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%d,"
                   "%.6f,%.6f,%.6f,%.6f,"
                   "%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,"
                   "%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,"
                   "%d,%d,%d\n",
                rep->seed, k, rep->met->water_frac, rep->met->land_frac,
                rep->met->entropy, rep->met->edge_frac, rep->met->pair_entropy,
                rep->met->n_patches, rep->met->speckle_tiles,
                rep->met->alt.moran, rep->met->hum.moran,
                rep->met->temp.moran, rep->met->fert.moran,
                rep->met->alt.min, rep->met->alt.max, rep->met->alt.mean,
                rep->met->hum.min, rep->met->hum.max, rep->met->hum.mean,
                rep->met->temp.min, rep->met->temp.max, rep->met->temp.mean,
                rep->met->fert.min, rep->met->fert.max, rep->met->fert.mean,
                rep->met->n_components, rep->met->largest_component,
                cin ? 1 : 0);
    }
    /* The survey re-centered the world window on each probed tile and
     * overwrote *rep->met: restore the replay-end state (window back on
     * the player, metrics recomputed) so a following json report or the
     * stdout summary describes the replayed state, not the last probe. */
    const pirr_entity_t *pl = &rep->sim->ents.ents[PIRR_PLAYER_ID];
    pirr_world_sync(&rep->sim->world, pl->base.x, pl->base.y, rep->sim->turn);
    pirr_world_metrics(&rep->sim->world, rep->met, &met_scr);
    const int pi = rlk_tilemap_index(&rep->sim->world.tm, pl->base.x, pl->base.y);
    rep->in_largest = pi >= 0 && met_scr.labels[pi] == rep->met->largest_label;
    if (owned)
        fclose(c);
    return 0;
}

/* Full run report as "pirr-report v5" JSON: hash, checkpoints, invariants,
 * credibility, window metrics. "-" writes to stdout. Returns 0, or 2 on
 * write error. */
static int
write_report_json(const char *prog, const report_t *rep,
                  const char *report_path) {
    FILE *o = stdout;
    int owned = 0;
    if (strcmp(report_path, "-") != 0) {
        o = fopen(report_path, "w");
        owned = 1;
    }
    if (!o) {
        fprintf(stderr, "%s: cannot write report %s\n", prog, report_path);
        return 2;
    }
    const pirr_metrics_t *met = rep->met;
    fprintf(o, "{\n  \"format\": \"pirr-report v5\",\n");
    fprintf(o, "  \"seed\": %" PRIu64 ",\n", rep->seed);
    fprintf(o, "  \"steps\": %ld,\n", rep->limit);
    fprintf(o, "  \"hash\": \"%016" PRIx64 "\",\n", rep->hash);
    fprintf(o, "  \"checkpoints\": [\n");
    for (int i = 0; i < rep->n_cp; i++)
        fprintf(o, "    {\"step\": %ld, \"hash\": \"%016" PRIx64 "\"}%s\n",
                rep->cp_step[i], rep->cp_hash[i], i + 1 < rep->n_cp ? "," : "");
    fprintf(o, "  ],\n");
    fprintf(o, "  \"invariants\": {\"entities_inside_window\": %s},\n",
            rep->invariant_ok ? "true" : "false");
    fprintf(o, "  \"credibility_ok\": %s,\n", rep->cred_ok ? "true" : "false");
    fprintf(o, "  \"world\": {\"w\": %d, \"h\": %d},\n",
            rep->sim->world.tm.w, rep->sim->world.tm.h);
    fprintf(o, "  \"metrics\": {\n");
    fprintf(o, "    \"tiles\": {");
    for (int t = 0; t < PIRR_TILE_COUNT; t++)
        fprintf(o, "%s\"%s\": %ld", t ? ", " : "", type_name((uint8_t)t),
                met->tiles[t]);
    fprintf(o, "},\n");
    fprintf(o, "    \"water_frac\": %.6f, \"land_frac\": %.6f,\n",
            met->water_frac, met->land_frac);
    fprintf(o, "    \"entropy\": %.6f, \"edge_frac\": %.6f,"
               " \"pair_entropy\": %.6f,\n",
            met->entropy, met->edge_frac, met->pair_entropy);
    fprintf(o, "    \"n_patches\": %d, \"speckle_tiles\": %d,\n",
            met->n_patches, met->speckle_tiles);
    fprintf(o, "    \"moran\": {\"altitude\": %.6f, \"humidity\": %.6f,"
               " \"temperature\": %.6f, \"fertility\": %.6f},\n",
            met->alt.moran, met->hum.moran, met->temp.moran, met->fert.moran);
    fprintf(o, "    \"fields\": {\n");
    const struct { const char *name;
                   const rlk_stats_field_t *fs; } fld[4] = {
        { "altitude", &met->alt }, { "humidity", &met->hum },
        { "temperature", &met->temp }, { "fertility", &met->fert }
    };
    for (int k = 0; k < 4; k++)
        fprintf(o, "      \"%s\": {\"min\": %.6f, \"max\": %.6f,"
                   " \"mean\": %.6f}%s\n",
                fld[k].name, fld[k].fs->min, fld[k].fs->max,
                fld[k].fs->mean, k + 1 < 4 ? "," : "");
    fprintf(o, "    },\n");
    fprintf(o, "    \"walkable\": {\"n_components\": %d,"
               " \"largest_component\": %d, \"largest_label\": %d,"
               " \"player_in_largest\": %s}\n",
            met->n_components, met->largest_component, met->largest_label,
            rep->in_largest ? "true" : "false");
    fprintf(o, "  }\n}\n");
    if (owned)
        fclose(o);
    return 0;
}

/* Plain summary on stdout: world tile counts over the loaded window,
 * invariants, death record. */
static void
write_summary(const report_t *rep) {
    const pirr_sim_t *sim = rep->sim;
    long counts[PIRR_TILE_COUNT] = {0};
    for (int i = 0; i < sim->world.tm.w * sim->world.tm.h; i++)
        counts[sim->world.tm.tiles[i].type]++;
    printf("seed %" PRIu64 "\n", rep->seed);
    printf("steps %ld\n", rep->limit);
    printf("hash %016" PRIx64 "\n", rep->hash);
    for (int t = 0; t < PIRR_TILE_COUNT; t++)
        printf("%s %ld\n", type_name((uint8_t)t), counts[t]);
    printf("invariants entities_inside_window %s\n",
           rep->invariant_ok ? "ok" : "VIOLATED");
    printf("invariants clock_cost_sum %s\n",
           rep->clock_ok ? "ok" : "VIOLATED");
    printf("invariants needs_in_bounds %s\n",
           rep->needs_ok ? "ok" : "VIOLATED");
    const pirr_entity_t *pl = &sim->ents.ents[PIRR_PLAYER_ID];
    assert(pl);
    printf("player dead %s\n", pl->dead ? "yes" : "no");
    if (pl->dead)
        printf("death cause %s\n", pirr_death_cause_name(pl->dead_cause));
}

/* CLI state filled by parse_args. */
typedef struct {
    uint64_t seed;
    int have_seed;             /* --seed was given */
    long steps;                /* -1 = all */
    long windows;
    int hash_only;
    const char *log_path;      /* at most one positional */
    const char *report_path;
    const char *csv_path;
    const char *load_path;
    const char *save_path;
} cli_cfg_t;

static int
bad_usage(const char *prog) {
    usage(prog, stderr);
    return 2;
}

/* Table-driven CLI parser, mirrors parse_args in src/app/main.c; pirr-cli
 * adds one positional (the action log) and a flag set by --seed.
 * Returns 0 ok, 1 help printed on stdout, 2 usage error. */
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
        { "-h", OPT_FLAG, NULL, NULL, 0, 0 },
        { "--help", OPT_FLAG, NULL, NULL, 0, 0 },
        { "--seed", OPT_U64, &cfg->seed, &cfg->have_seed, 0, 0 },
        { "--steps", OPT_LONG, &cfg->steps, NULL, -1, LONG_MAX },
        { "--windows", OPT_LONG, &cfg->windows, NULL, 1, INT_MAX },
        { "--report-json", OPT_STR, &cfg->report_path, NULL, 0, 0 },
        { "--report-csv", OPT_STR, &cfg->csv_path, NULL, 0, 0 },
        { "--hash-only", OPT_FLAG, &cfg->hash_only, NULL, 0, 0 },
        { "--load", OPT_STR, &cfg->load_path, NULL, 0, 0 },
        { "--save", OPT_STR, &cfg->save_path, NULL, 0, 0 },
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
            cfg->log_path = a;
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
            if (o->kind == OPT_STR) {
                *(const char **)o->dst = v;
            } else if (o->kind == OPT_U64) {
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
        }
        if (o->flag)
            *o->flag = 1;
    }
    return 0;
}

int
main(int argc, char **argv) {
    const char *slash = strrchr(argv[0], '/');
    const char *prog = slash ? slash + 1 : argv[0];

    if (argc >= 2 && argv[1][0] != '-') {
        if (strcmp(argv[1], "verify") == 0)
            return verify_main(prog, argc - 1, argv + 1);
        if (strcmp(argv[1], "dump") == 0)
            return cmd_dump(prog, argc - 1, argv + 1);
        if (strcmp(argv[1], "map") == 0)
            return cmd_map(prog, argc - 1, argv + 1);
        if (strcmp(argv[1], "stop") == 0)
            return cmd_stop(prog, argc - 1, argv + 1);
        if (strcmp(argv[1], "bisect") == 0)
            return cmd_bisect(prog, argc - 1, argv + 1);
        if (strcmp(argv[1], "fork") == 0)
            return cmd_fork(prog, argc - 1, argv + 1);
        /* any other bare word is the action log positional */
    }

    cli_cfg_t cfg = { .steps = -1, .windows = 1 };
    const int prc = parse_args(argc, argv, prog, &cfg);
    if (prc == 1)
        return 0;               /* -h/--help printed on stdout */
    if (prc != 0)
        return 2;
    uint64_t seed = cfg.seed;   /* non-const: merged with the log's "# seed" */
    const char *log_path = cfg.log_path;
    const char *report_path = cfg.report_path;
    const char *csv_path = cfg.csv_path;
    const int windows = (int)cfg.windows;
    const char *load_path = cfg.load_path;
    const char *save_path = cfg.save_path;
    const long steps = cfg.steps;
    const int hash_only = cfg.hash_only;
    int have_seed = cfg.have_seed;

    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log = { .actions = actions, .cap = PIRR_ACTION_LOG_CAP_MAX };
    const int lrc = load_log(prog, log_path, &log);
    if (lrc)
        return lrc;
    const long n_actions = (long)log.n;

    if (log.have_seed) {
        if (have_seed && seed != log.seed) {
            fprintf(stderr, "%s: --seed %" PRIu64 " conflicts with action log"
                    " \"# seed %" PRIu64 "\"\n", prog, seed, log.seed);
            return 2;
        }
        seed = log.seed;
        have_seed = 1;
    }
    if (!have_seed) {
        usage(prog, stderr);
        return 2;
    }
    if (windows > 1 && !csv_path) {
        usage(prog, stderr);    /* --windows only makes sense with --report-csv */
        return 2;
    }

    long limit = (steps < 0 || steps > n_actions) ? n_actions : steps;

    pirr_sim_t sim;
    pirr_sim_init(&sim, seed, &wbuf);

    if (load_path) {
        FILE *sf = fopen(load_path, "rb");
        rlk_err_t e = sf ? pirr_sim_load(&sim, sf) : RLK_E_INVALID;
        if (sf)
            fclose(sf);
        if (e != RLK_OK) {
            fprintf(stderr, "%s: cannot load %s (bad file or seed mismatch)\n",
                    prog, load_path);
            return 4;
        }
    }

    static uint64_t cp_hash[PIRR_ACTION_LOG_CAP_MAX / CHECKPOINT_EVERY + 2];
    static long    cp_step[PIRR_ACTION_LOG_CAP_MAX / CHECKPOINT_EVERY + 2];
    int n_cp = 0;
    cp_step[n_cp] = 0;
    cp_hash[n_cp] = pirr_sim_hash(&sim);
    n_cp++;

    /* Debug invariant: the clock advances by exactly the applied action's
     * cost -- except `sleep`, cut short at a P3 need, which may advance less
     * (never more). Sum of the effective advances = clock advance. */
    const uint64_t clock0 = sim.turn;   /* after init or --load */
    uint64_t cost_sum = 0;
    int invariant_ok = 1;
    int needs_ok = 1;
    for (long i = 0; i < limit; i++) {
        const uint64_t prev = sim.turn;
        pirr_sim_apply(&sim, actions[i]);
        const uint64_t d = sim.turn - prev;
        const uint64_t nominal = pirr_action_cost(&actions[i]);
        if (d > nominal || (d != nominal && actions[i].kind != PIRR_ACT_SLEEP))
            invariant_ok = 0;
        cost_sum += d;
        if (!entities_inside_window(&sim))
            invariant_ok = 0;
        if (!needs_in_bounds(&sim))
            needs_ok = 0;
        if ((i + 1) % CHECKPOINT_EVERY == 0) {
            cp_step[n_cp] = (long)(i + 1);
            cp_hash[n_cp] = pirr_sim_hash(&sim);
            n_cp++;
        }
    }
    uint64_t hash = pirr_sim_hash(&sim);
    cp_step[n_cp] = limit;
    cp_hash[n_cp] = hash;
    n_cp++;
    const int clock_ok = sim.turn == clock0 + cost_sum;

    if (save_path) {
        FILE *sf = fopen(save_path, "wb");
        rlk_err_t e = sf ? pirr_sim_save(&sim, sf) : RLK_E_INVALID;
        if (sf)
            fclose(sf);
        if (e != RLK_OK) {
            fprintf(stderr, "%s: cannot write save %s\n", prog, save_path);
            return 4;
        }
    }

    if (hash_only) {
        printf("%016" PRIx64 "\n", hash);
        return 0;
    }

    /* Window metrics, computed only on request (the plain fuzz path never
     * asks for a report). */
    pirr_metrics_t met;
    report_t rep = { .sim = &sim, .seed = seed, .limit = limit, .hash = hash,
                     .cp_hash = cp_hash, .cp_step = cp_step, .n_cp = n_cp,
                     .invariant_ok = invariant_ok, .clock_ok = clock_ok,
                     .needs_ok = needs_ok, .met = &met };
    if (report_path || csv_path) {
        pirr_world_metrics(&sim.world, &met, &met_scr);
        rep.cred_ok = pirr_metrics_plausible(&sim.world, &met);
        const pirr_entity_t *pl = &sim.ents.ents[PIRR_PLAYER_ID];
        const int pi = rlk_tilemap_index(&sim.world.tm, pl->base.x, pl->base.y);
        rep.in_largest = pi >= 0 && met_scr.labels[pi] == met.largest_label;
    }
    if (csv_path) {
        const int rc = write_report_csv(prog, &rep, csv_path, windows);
        if (rc)
            return rc;
    }
    if (report_path) {
        const int rc = write_report_json(prog, &rep, report_path);
        if (rc)
            return rc;
    }

    /* Plain summary on stdout, unless a report already went there. */
    if ((!report_path || strcmp(report_path, "-") != 0)
        && (!csv_path || strcmp(csv_path, "-") != 0))
        write_summary(&rep);
    return 0;
}
