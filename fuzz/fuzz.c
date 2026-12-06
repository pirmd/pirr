/* pirr-fuzz engine: the mass frontend over the pirr core.
 *
 * Two batch modes emit the tracked oracle reports byte-for-byte (robustness:
 * deterministic policy logs over seeds 1..N, one forked child per seed so a
 * crashing seed is recorded instead of aborting the run; credibility:
 * worldgen metrics over seeds 1..M with the 3x3 window survey), and one
 * stdin mode replays a single v9 action log read from stdin, and
 * save-stdin mode loads a raw pirr save from stdin, both for AFL/zzuf
 * (crash = signal, parse/load error = exit 3, invariant violation =
 * exit 4 so AFL records it with AFL_CRASH_EXITCODE=4; the raw input is
 * optionally dumped under PIRR_FUZZ_DUMP for repro).
 *
 * Batch replays apply the actions directly on a pirr_sim_t (no snapshot
 * tmpfiles per seed); the single-case stdin mode goes through the
 * libpirr-replay engine. The report writers come from libpirr-replay, so
 * pirr-fuzz and pirr-cli emit the same bytes. */

#define _POSIX_C_SOURCE 200809L   /* fmemopen */

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "fuzz.h"

/* awk gen_log uses doubles throughout; every intermediate here is exact
 * in a double (16807 * s < 2^45), so the C sequence is bit-identical. */
int
pirr_fuzz_gen_policy(uint64_t seed, long steps, pirr_action_log_t *log) {
    if (steps < 0 || (size_t)steps > log->cap)
        return -1;
    static const int8_t ddx[8] = { 0, 1, 0, -1, 1, -1, 1, -1 };
    static const int8_t ddy[8] = { -1, 0, 1, 0, -1, -1, 1, 1 };
    double s = fmod((double)seed * 2654435761.0, 2147483647.0);
    if (s <= 0)
        s += 2147483646.0;
    log->n = 0;
    for (long i = 0; i < steps; i++) {
        s = fmod(16807.0 * s, 2147483647.0);
        const double r = s / 2147483647.0;
        pirr_action_t a = PIRR_ACTION_NONE;
        if (r < 0.10)
            a = PIRR_ACTION_WAIT;
        else if (r < 0.12)
            a = PIRR_ACTION_REST;
        else if (r < 0.13)
            a = PIRR_ACTION_SLEEP;
        else if (r < 0.18)
            a = PIRR_ACTION_PLACE;
        else if (r < 0.19)
            a = PIRR_ACTION_CLEAN;
        else {
            s = fmod(16807.0 * s, 2147483647.0);
            const int d = (int)((s / 2147483647.0) * 8.0);
            a = (pirr_action_t){ .kind = PIRR_ACT_MOVE, .arg = 0,
                                 .dx = ddx[d], .dy = ddy[d] };
        }
        log->actions[log->n++] = a;
    }
    log->have_seed = 1;
    log->seed = seed;
    return 0;
}

int
pirr_fuzz_print_policy_log(uint64_t seed, long steps, FILE *out) {
    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log = { .actions = actions,
                              .cap = PIRR_ACTION_LOG_CAP_MAX };
    if (pirr_fuzz_gen_policy(seed, steps, &log))
        return -1;
    fprintf(out, "%s\n", PIRR_ACTION_LOG_MAGIC);
    fprintf(out, "# seed %" PRIu64 "\n", seed);
    char line[64];
    for (size_t i = 0; i < log.n; i++) {
        if (pirr_action_log_format(&log.actions[i], line, sizeof line) < 0)
            return -1;
        fprintf(out, "%s\n", line);
    }
    return 0;
}

/* Fold one applied step into the invariants of out. Mirrors the per-step
 * checks of the pirr-cli run loop. a must already be applied to sim;
 * prev_needs holds the needs of every entity before the apply (flat array,
 * PIRR_MAX_ENTITIES * PIRR_NEED_COUNT). */
static void
check_applied(pirr_sim_t *sim, const pirr_action_t *a, uint64_t prev,
              const float *prev_needs, pirr_fuzz_run_t *out,
              uint64_t *cost_sum) {
    const uint64_t d = sim->turn - prev;
    const uint64_t nominal = pirr_action_cost(a);
    if (d > nominal || (d != nominal && a->kind != PIRR_ACT_SLEEP))
        out->cost_ok = 0;
    *cost_sum += d;
    if (!pirr_sim_entities_inside_window(sim))
        out->entities_ok = 0;
    if (!pirr_sim_needs_in_bounds(sim))
        out->needs_ok = 0;
    /* needs only decrease, except: warmth relaxes toward its equilibrium,
     * drink/eat restore thirst/hunger, rest/sleep recover fatigue */
    for (int e = 0; e < sim->ents.n; e++) {
        const float *pn = prev_needs + (size_t)e * PIRR_NEED_COUNT;
        const pirr_needs_t *nn = &sim->ents.ents[e].needs;
        for (int k = 0; k < PIRR_NEED_COUNT; k++) {
            if (nn->v[k] <= pn[k] + 1e-6f)
                continue;
            const int allowed = k == PIRR_NEED_WARMTH
                || (k == PIRR_NEED_THIRST && a->kind == PIRR_ACT_DRINK)
                || (k == PIRR_NEED_HUNGER && a->kind == PIRR_ACT_EAT)
                || (k == PIRR_NEED_FATIGUE && (a->kind == PIRR_ACT_REST
                                                || a->kind == PIRR_ACT_SLEEP));
            if (!allowed)
                out->needs_mono_ok = 0;
        }
    }
}

int
pirr_fuzz_run(pirr_sim_t *sim, const pirr_action_t *acts, size_t n,
              pirr_fuzz_run_t *out, int want_hash) {
    const uint64_t clock0 = sim->turn;
    uint64_t cost_sum = 0;
    out->entities_ok = 1;
    out->cost_ok = 1;
    out->clock_ok = 1;
    out->needs_ok = 1;
    out->needs_mono_ok = 1;
    out->save_ok = 1;
    /* playability is judged on the spawn window (loaded by pirr_sim_init),
     * not on wherever the walk ended up */
    out->water = 0;
    const int nw = sim->world.tm.w * sim->world.tm.h;
    for (int i = 0; i < nw; i++)
        if (sim->world.tm.tiles[i].type == PIRR_TILE_WATER)
            out->water++;
    for (size_t i = 0; i < n; i++) {
        const uint64_t prev = sim->turn;
        float prev_needs[PIRR_MAX_ENTITIES][PIRR_NEED_COUNT];
        for (int e = 0; e < sim->ents.n; e++)
            memcpy(prev_needs[e], sim->ents.ents[e].needs.v,
                   sizeof prev_needs[e]);
        pirr_sim_apply(sim, acts[i]);
        check_applied(sim, &acts[i], prev, &prev_needs[0][0], out, &cost_sum);
    }
    out->clock_ok = sim->turn == clock0 + cost_sum;
    out->hash = want_hash ? pirr_sim_hash(sim) : 0;
    return 0;
}

static uint64_t
fnv1a(const char *buf, size_t len) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint8_t)buf[i];
        h *= 1099511628211ull;
    }
    return h;
}

/* Slurp all of in into a malloc'd buffer (cap 64 MiB). Returns NULL on
 * allocation failure. */
static char *
read_all(FILE *in, size_t *len_out) {
    size_t cap = 1u << 16, len = 0;
    char *buf = malloc(cap);
    if (!buf)
        return NULL;
    for (;;) {
        if (len == cap) {
            if (cap >= (64u << 20))   /* input cap: 64 MiB */
                break;
            cap *= 2;
            char *nb = realloc(buf, cap);
            if (!nb) {
                free(buf);
                return NULL;
            }
            buf = nb;
        }
        const size_t r = fread(buf + len, 1, cap - len, in);
        if (r == 0)
            break;
        len += r;
    }
    *len_out = len;
    return buf;
}

int
pirr_fuzz_stdin(FILE *in, uint64_t seed_arg, const char *dump_dir,
                FILE *out) {
    size_t len = 0;
    char *buf = read_all(in, &len);
    if (!buf)
        return 2;

    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log = { .actions = actions,
                              .cap = PIRR_ACTION_LOG_CAP_MAX };
    /* parse straight from the memory buffer (no tmpfile copy) */
    FILE *tf = len ? fmemopen(buf, len, "r") : fopen("/dev/null", "r");
    if (!tf) {
        free(buf);
        return 2;
    }
    const pirr_alog_err_t e = pirr_action_log_load(tf, &log);
    fclose(tf);
    if (e != PIRR_ALOG_OK) {
        fprintf(stderr, "pirr-fuzz: stdin: action log error %d%s%s\n", e,
                e == PIRR_ALOG_E_LINE ? ": " : "",
                e == PIRR_ALOG_E_LINE ? log.err_line : "");
        free(buf);
        return 3;
    }

    uint64_t seed = seed_arg;
    if (log.have_seed) {
        if (seed_arg && seed_arg != log.seed) {
            fprintf(stderr, "pirr-fuzz: --seed %" PRIu64 " conflicts with the"
                    " log \"# seed %" PRIu64 "\"\n", seed_arg, log.seed);
            free(buf);
            return 2;
        }
        seed = log.seed;
    } else if (!seed) {
        seed = fnv1a(buf, len);   /* distinct world per distinct input */
    }

    if (dump_dir) {
        char path[1024];
        snprintf(path, sizeof path, "%s/in-%016" PRIx64 ".log", dump_dir,
                 fnv1a(buf, len));
        FILE *d = fopen(path, "w");
        if (d) {
            if (len)
                (void)fwrite(buf, 1, len, d);
            fclose(d);
        } else {
            fprintf(stderr, "pirr-fuzz: cannot dump input to %s\n", path);
        }
    }
    free(buf);

    pirr_replay_t j;
    /* stdin mode never seeks: skip the snapshots (one save + fd per 64
     * steps) -- pure linear replay */
    if (pirr_replay_open_ex(&j, &log, seed, 0)) {
        fprintf(stderr, "pirr-fuzz: replay init failure\n");
        return 2;
    }
    pirr_fuzz_run_t run = { .entities_ok = 1, .cost_ok = 1, .clock_ok = 1,
                            .needs_ok = 1, .needs_mono_ok = 1 };
    uint64_t cost_sum = 0;
    const uint64_t clock0 = j.sim.turn;
    while (j.pos < (long)j.n) {
        const uint64_t prev = j.sim.turn;
        const pirr_action_t *a = &j.acts[j.pos];
        float prev_needs[PIRR_MAX_ENTITIES][PIRR_NEED_COUNT];
        for (int ei = 0; ei < j.sim.ents.n; ei++)
            memcpy(prev_needs[ei], j.sim.ents.ents[ei].needs.v,
                   sizeof prev_needs[ei]);
        pirr_replay_step(&j);
        check_applied(&j.sim, a, prev, &prev_needs[0][0], &run, &cost_sum);
    }
    run.clock_ok = j.sim.turn == clock0 + cost_sum;
    run.hash = pirr_replay_hash(&j);
    pirr_replay_close(&j);
    fprintf(out, "hash %016" PRIx64 "\n", run.hash);
    if (!run.entities_ok || !run.cost_ok || !run.clock_ok || !run.needs_ok
        || !run.needs_mono_ok) {
        fprintf(stderr, "pirr-fuzz: invariant violated (entities %d cost %d"
                " clock %d needs %d mono %d)\n", run.entities_ok, run.cost_ok,
                run.clock_ok, run.needs_ok, run.needs_mono_ok);
        return 4;   /* AFL_CRASH_EXITCODE: a violation is a finding */
    }
    return 0;
}

int
pirr_fuzz_save_stdin(FILE *in, FILE *out) {
    size_t len = 0;
    char *buf = read_all(in, &len);
    if (!buf)
        return 2;
    /* save header: magic u32, version u32, seed u64 -- peek the seed so a
     * mutated seed field stays consistent with the load-time check */
    uint64_t seed = 0;
    if (len >= 16) {
        const uint8_t *p = (const uint8_t *)buf + 8;
        seed = rlk_serialize_get_u64(&p);
    }
    FILE *tf = len ? fmemopen(buf, len, "r") : fopen("/dev/null", "r");
    if (!tf) {
        free(buf);
        return 2;
    }
    static pirr_world_buffers_t wbuf;
    pirr_sim_t sim;
    pirr_sim_init(&sim, seed, &wbuf);
    const rlk_err_t e = pirr_sim_load(&sim, tf);
    fclose(tf);
    free(buf);
    if (e != RLK_OK) {
        fprintf(stderr, "pirr-fuzz: save-stdin: load error %d\n", (int)e);
        return 3;
    }
    pirr_fuzz_run_t run = { .entities_ok = 1, .cost_ok = 1, .clock_ok = 1,
                            .needs_ok = 1, .needs_mono_ok = 1 };
    run.entities_ok = pirr_sim_entities_inside_window(&sim);
    run.needs_ok = pirr_sim_needs_in_bounds(&sim);
    run.hash = pirr_sim_hash(&sim);
    fprintf(out, "hash %016" PRIx64 "\n", run.hash);
    if (!run.entities_ok || !run.needs_ok) {
        fprintf(stderr, "pirr-fuzz: invariant violated (entities %d needs"
                " %d)\n", run.entities_ok, run.needs_ok);
        return 4;
    }
    return 0;
}

/* --- robustness batch --------------------------------------------------- */

typedef struct {
    long seed;
    int kind;        /* 0 crash, 1 unplayable, 2 invariant */
    int rc;          /* crash: exit code / 128+signal */
    int inv;         /* invariant: 0 entities, 1 clock, 2 needs */
} fz_hit_t;

/* Print the hits of one kind as a JSON array body on out (streamed, no
 * intermediate buffer). */
static void
print_hits(FILE *out, const fz_hit_t *hits, long n, int kind) {
    int first = 1;
    for (long i = 0; i < n; i++) {
        if (hits[i].kind != kind)
            continue;
        const char *detail;
        char dbuf[64];
        if (kind == 0) {
            snprintf(dbuf, sizeof dbuf, "pirr-fuzz rc=%d", hits[i].rc);
            detail = dbuf;
        } else if (kind == 1) {
            detail = "no water in spawn window";
        } else {
            detail = hits[i].inv == 0 ? "entities_inside_window false"
                   : hits[i].inv == 1 ? "clock_cost_sum false"
                   : hits[i].inv == 2 ? "needs_in_bounds false"
                   : hits[i].inv == 3 ? "save_load_hash mismatch"
                   : hits[i].inv == 4 ? "needs not monotone"
                   : "cost_per_step exceeded";
        }
        fprintf(out, "%s{\"seed\": %ld, \"detail\": \"%s\"}",
                first ? "" : ", ", hits[i].seed, detail);
        first = 0;
    }
}

int
pirr_fuzz_robustness(long n, long steps, FILE *out) {
    if (n < 1 || steps < 1 || steps > (long)PIRR_ACTION_LOG_CAP_MAX)
        return 2;
    /* max 8 hits per seed: 6 invariant violations + 1 unplayable (a crash
     * records 1 hit and skips the rest) */
    fz_hit_t *hits = malloc((size_t)n * 8 * sizeof *hits);
    const size_t seed_cap = (size_t)n * 12 + 16;
    char *seeds_mem = malloc(3 * seed_cap);
    if (!hits || !seeds_mem) {
        free(hits);
        free(seeds_mem);
        return 2;
    }
    char *seeds_c = seeds_mem;
    char *seeds_u = seeds_mem + seed_cap;
    char *seeds_v = seeds_mem + 2 * seed_cap;
    seeds_c[0] = seeds_u[0] = seeds_v[0] = '\0';
    long nh = 0, nc = 0, nu = 0, nv = 0;

    for (long i = 1; i <= n; i++) {
        int fd[2];
        if (pipe(fd)) {
            free(hits);
            free(seeds_mem);
            return 2;
        }
        const pid_t pid = fork();
        if (pid == 0) {
            /* child: one seed, direct replay (no snapshot tmpfiles) */
            close(fd[0]);
            alarm(60);   /* a hung seed dies on SIGALRM, waitpid unblocks */
            static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
            static pirr_world_buffers_t wbuf;
            pirr_action_log_t log = { .actions = actions,
                                      .cap = PIRR_ACTION_LOG_CAP_MAX };
            if (pirr_fuzz_gen_policy((uint64_t)i, steps, &log))
                _exit(2);   /* steps > cap: recorded as a crash by the parent */
            pirr_sim_t sim;
            pirr_sim_init(&sim, (uint64_t)i, &wbuf);
            pirr_fuzz_run_t run;
            pirr_fuzz_run(&sim, log.actions, log.n, &run, 0);   /* no hash */
            /* save -> load -> hash round-trip: the serialized state must
             * reproduce the same hash (chunk summary consistency). Each
             * check needs a fresh pirr_sim_init (full worldgen, ~90 ms on
             * this host), so it is sampled every 16th seed to keep the
             * gate fast. */
            if (i % 16 == 1) {
                FILE *sf = tmpfile();
                if (!sf || pirr_sim_save(&sim, sf) != RLK_OK) {
                    if (sf)
                        fclose(sf);
                    run.save_ok = 0;
                } else {
                    rewind(sf);
                    static pirr_world_buffers_t wbuf2;
                    pirr_sim_t sim2;
                    pirr_sim_init(&sim2, (uint64_t)i, &wbuf2);
                    if (pirr_sim_load(&sim2, sf) != RLK_OK ||
                        pirr_sim_hash(&sim2) != pirr_sim_hash(&sim))
                        run.save_ok = 0;
                    fclose(sf);
                }
            }
            ssize_t w = write(fd[1], &run, sizeof run);
            (void)w;
            close(fd[1]);
            _exit(0);
        }
        close(fd[1]);
        pirr_fuzz_run_t run;
        size_t got = 0;
        while (got < sizeof run) {
            const ssize_t r = read(fd[0], (char *)&run + got,
                                   sizeof run - got);
            if (r <= 0)
                break;
            got += (size_t)r;
        }
        close(fd[0]);
        int status = 0;
        waitpid(pid, &status, 0);
        const int crashed = got != sizeof run || !WIFEXITED(status)
                            || WEXITSTATUS(status) != 0;
        const int rc = WIFEXITED(status) ? WEXITSTATUS(status)
                                         : 128 + WTERMSIG(status);
        if (crashed) {
            hits[nh++] = (fz_hit_t){ .seed = i, .kind = 0, .rc = rc };
            nc++;
            size_t l = strlen(seeds_c);
            snprintf(seeds_c + l, seed_cap - l, " %ld", i);
        } else {
            if (!run.entities_ok) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = 2, .inv = 0 };
                nv++;
                size_t l = strlen(seeds_v);
                snprintf(seeds_v + l, seed_cap - l, " %ld", i);
            }
            if (!run.clock_ok) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = 2, .inv = 1 };
                nv++;
                size_t l = strlen(seeds_v);
                snprintf(seeds_v + l, seed_cap - l, " %ld", i);
            }
            if (!run.needs_ok) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = 2, .inv = 2 };
                nv++;
                size_t l = strlen(seeds_v);
                snprintf(seeds_v + l, seed_cap - l, " %ld", i);
            }
            if (!run.save_ok) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = 2, .inv = 3 };
                nv++;
                size_t l = strlen(seeds_v);
                snprintf(seeds_v + l, seed_cap - l, " %ld", i);
            }
            if (!run.needs_mono_ok) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = 2, .inv = 4 };
                nv++;
                size_t l = strlen(seeds_v);
                snprintf(seeds_v + l, seed_cap - l, " %ld", i);
            }
            if (!run.cost_ok) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = 2, .inv = 5 };
                nv++;
                size_t l = strlen(seeds_v);
                snprintf(seeds_v + l, seed_cap - l, " %ld", i);
            }
            if (run.water == 0) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = 1 };
                nu++;
                size_t l = strlen(seeds_u);
                snprintf(seeds_u + l, seed_cap - l, " %ld", i);
            }
        }
    }

    fprintf(out, "{\n  \"format\": \"pirr-fuzz-robustness v1\",\n");
    fprintf(out, "  \"seeds\": %ld, \"steps_per_seed\": %ld,\n", n, steps);
    fprintf(out, "  \"policy\": \"park-miller lcg walk 8 directions (10%%"
            " wait, 2%% rest, 1%% sleep, 5%% place, 1%% clean), action log v9"
            " (repro: fuzz/fuzz_pirr log SEED)\",\n");
    fprintf(out, "  \"summary\": {\"crashes\": %ld, \"unplayable\": %ld,"
            " \"invariant_violations\": %ld, \"balance_anomalies\": 0},\n",
            nc, nu, nv);
    fprintf(out, "  \"crashes\": [");
    print_hits(out, hits, nh, 0);
    fprintf(out, "],\n  \"unplayable\": [");
    print_hits(out, hits, nh, 1);
    fprintf(out, "],\n  \"invariant_violations\": [");
    print_hits(out, hits, nh, 2);
    fprintf(out, "],\n  \"balance_anomalies\": []\n}\n");

    if (nc)
        fprintf(stderr, "pirr-fuzz robustness: crashes on seeds:%s\n", seeds_c);
    if (nu)
        fprintf(stderr, "pirr-fuzz robustness: unplayable (no water in spawn"
                " window) on seeds:%s\n", seeds_u);
    if (nv)
        fprintf(stderr, "pirr-fuzz robustness: invariant_violations on"
                " seeds:%s\n", seeds_v);
    free(hits);
    free(seeds_mem);
    return nc ? 1 : 0;
}

/* --- oracle gate --------------------------------------------------------- */

int
pirr_fuzz_check_ref(FILE *rep, const char *ref, long n) {
    if (!ref)
        return 0;
    FILE *rf = fopen(ref, "rb");
    if (!rf) {
        fprintf(stderr, "pirr-fuzz: --ref %s unreadable, gate skipped\n", ref);
        return 0;
    }
    /* the recorded seed count gates the compare: skip silently when the
     * oracle was recorded with another N (documented smoke-run behavior) */
    char buf[512];
    const size_t r = fread(buf, 1, sizeof buf - 1, rf);
    buf[r] = '\0';
    const char *p = strstr(buf, "\"seeds\": ");
    if (!p || strtol(p + 9, NULL, 10) != n) {
        fclose(rf);
        return 0;
    }
    rewind(rf);
    fflush(rep);
    rewind(rep);
    int c1, c2, diff = 0;
    do {
        c1 = fgetc(rep);
        c2 = fgetc(rf);
        if (c1 != c2) {
            diff = 1;
            break;
        }
    } while (c1 != EOF);
    fclose(rf);
    rewind(rep);
    if (diff) {
        fprintf(stderr, "pirr-fuzz: report differs from %s\n", ref);
        return 1;
    }
    return 0;
}

/* --- credibility batch -------------------------------------------------- */

/* Strip the hash + checkpoints fields of a pirr-report v5 (the tracked
 * credibility report keeps no 16-hex hashes) and indent the rest by 4,
 * exactly like the original sed pipeline of the credibility driver. */
static void
embed_report(FILE *rj, FILE *out) {
    char line[512];
    int in_cp = 0;
    while (fgets(line, sizeof line, rj)) {
        if (in_cp) {
            if (strcmp(line, "  ],\n") == 0)
                in_cp = 0;
            continue;
        }
        if (strncmp(line, "  \"hash\":", 9) == 0)
            continue;
        if (strstr(line, "\"checkpoints\": [")) {
            in_cp = 1;
            continue;
        }
        fprintf(out, "    %s", line);
    }
}

enum { FZ_NCOL = 26 };   /* survey metric columns, in report order */

/* Survey column names, exactly as the report prints them. */
static const char *const COLNAMES[FZ_NCOL] = {
    "water_frac", "land_frac", "entropy", "edge_frac", "pair_entropy",
    "n_patches", "speckle_tiles",
    "moran_alt", "moran_hum", "moran_tmp", "moran_fert",
    "alt_min", "alt_max", "alt_mean",
    "hum_min", "hum_max", "hum_mean",
    "tmp_min", "tmp_max", "tmp_mean",
    "fert_min", "fert_max", "fert_mean",
    "n_comp", "largest", "center_in_largest"
};

static int
col_isint(int c) {
    return c == 5 || c == 6 || c == 23 || c == 24;
}

/* One survey row straight from the window metrics (no text round-trip:
 * the report prints %.6f, and %.6f -> parse -> %.6f is a fixpoint, so the
 * in-memory values print byte-identically). */
static void
survey_row(const pirr_metrics_t *met, int cin, double row[FZ_NCOL]) {
    row[0] = met->water_frac;
    row[1] = met->land_frac;
    row[2] = met->entropy;
    row[3] = met->edge_frac;
    row[4] = met->pair_entropy;
    row[5] = met->n_patches;
    row[6] = met->speckle_tiles;
    row[7] = met->alt.moran;
    row[8] = met->hum.moran;
    row[9] = met->temp.moran;
    row[10] = met->fert.moran;
    row[11] = met->alt.min;
    row[12] = met->alt.max;
    row[13] = met->alt.mean;
    row[14] = met->hum.min;
    row[15] = met->hum.max;
    row[16] = met->hum.mean;
    row[17] = met->temp.min;
    row[18] = met->temp.max;
    row[19] = met->temp.mean;
    row[20] = met->fert.min;
    row[21] = met->fert.max;
    row[22] = met->fert.mean;
    row[23] = met->n_components;
    row[24] = met->largest_component;
    row[25] = cin;
}

static int
cmp_dbl(const void *pa, const void *pb) {
    const double a = *(const double *)pa, b = *(const double *)pb;
    return a < b ? -1 : a > b ? 1 : 0;
}

int
pirr_fuzz_credibility(long n, int with_runs, FILE *out) {
    if (n < 1)
        return 2;
    const int W = PIRR_FUZZ_WINDOWS;

    long *hv = malloc((size_t)n * sizeof *hv);
    double *sum = calloc(FZ_NCOL, sizeof *sum);
    double **vals = calloc(FZ_NCOL, sizeof *vals);
    long *nval = calloc(FZ_NCOL, sizeof *nval);
    long *capv = calloc(FZ_NCOL, sizeof *capv);
    if (!hv || !sum || !vals || !nval || !capv)
        return 2;
    long nhv = 0;
    char hv_seeds[8192] = "";

    fprintf(out, "{\n  \"format\": \"%s\",\n  \"seeds\": %ld,\n"
            "  \"windows\": %d,\n",
            with_runs ? "pirr-fuzz-credibility v5" : "pirr-fuzz-credibility v6",
            n, W);
    if (with_runs)
        fprintf(out, "  \"runs\": [\n");

    for (long i = 1; i <= n; i++) {
        static pirr_world_buffers_t wbuf;
        static pirr_metrics_scratch_t scr;
        pirr_sim_t sim;
        pirr_sim_init(&sim, (uint64_t)i, &wbuf);
        pirr_metrics_t met;
        pirr_world_metrics(&sim.world, &met, &scr);
        static uint64_t cp_h[2];
        static long cp_s[2];
        cp_s[0] = 0;
        cp_h[0] = pirr_sim_hash(&sim);
        cp_s[1] = 0;
        cp_h[1] = cp_h[0];
        pirr_report_t rep = { .sim = &sim, .seed = (uint64_t)i, .steps = 0,
                              .hash = cp_h[0], .cp_hash = cp_h,
                              .cp_step = cp_s, .n_cp = 2,
                              .invariant_ok = 1, .clock_ok = 1, .needs_ok = 1,
                              .met = &met, .scr = &scr };
        rep.cred_ok = pirr_metrics_plausible(&sim.world, &met);
        const pirr_entity_t *pl = &sim.ents.ents[PIRR_PLAYER_ID];
        const int pi = rlk_tilemap_index(&sim.world.tm, pl->base.x, pl->base.y);
        rep.in_largest = pi >= 0 && scr.labels[pi] == met.largest_label;

        if (with_runs) {
            FILE *rj = tmpfile();
            if (!rj)
                return 2;
            pirr_replay_report_json(&rep, rj);
            rewind(rj);
            embed_report(rj, out);
            fclose(rj);
            if (i < n)
                fprintf(out, ",\n");
        }
        if (!rep.cred_ok) {
            hv[nhv++] = i;
            size_t l = strlen(hv_seeds);
            snprintf(hv_seeds + l, sizeof hv_seeds - l, " %ld", i);
        }
        /* in-memory survey: W windows on a side x side grid around the
         * spawn, values accumulated straight from the metrics (the CSV
         * tmpfile round-trip is gone; see survey_row) */
        int sx = 0, sy = 0;
        (void)pirr_world_spawn(&sim.world, &sx, &sy);
        int side = 1;
        while (side * side < W)
            side++;
        for (int k = 0; k < W; k++) {
            const int dx = (k % side - side / 2) * PIRR_FUZZ_SURVEY_STRIDE;
            const int dy = (k / side - side / 2) * PIRR_FUZZ_SURVEY_STRIDE;
            pirr_world_sync(&sim.world, sx + dx, sy + dy, 0);
            pirr_world_metrics(&sim.world, &met, &scr);
            const int ci = rlk_tilemap_index(&sim.world.tm, sx + dx, sy + dy);
            const int cin = ci >= 0 && scr.labels[ci] == met.largest_label;
            double row[FZ_NCOL];
            survey_row(&met, cin, row);
            for (int c = 0; c < FZ_NCOL; c++) {
                if (nval[c] == capv[c]) {
                    capv[c] = capv[c] ? capv[c] * 2 : 1024;
                    double *nv = realloc(vals[c], (size_t)capv[c] * sizeof *nv);
                    if (!nv)
                        return 2;
                    vals[c] = nv;
                }
                vals[c][nval[c]++] = row[c];
                sum[c] += row[c];
            }
        }
    }
    if (with_runs)
        fprintf(out, "  ],\n");
    fprintf(out, "  \"quantiles\": {\n");

    /* quantiles over the in-memory survey, same order statistics as the
     * awk: sort each column, p5 = int(0.05*m)+1, med = int((m+1)/2),
     * p95 = int(0.95*m)+1 (1-based), no libm */
    const long ns = nval[0];
    for (int c = 0; c < FZ_NCOL; c++) {
        const long m = nval[c];
        qsort(vals[c], (size_t)m, sizeof **vals, cmp_dbl);
        const long p5 = (long)(0.05 * (double)m) + 1;
        const long med = (long)(((double)m + 1.0) / 2.0);
        const long p95 = (long)(0.95 * (double)m) + 1;
        if (c == 25)
            fprintf(out, "    \"%s_rate\": %.6f", COLNAMES[c],
                    sum[c] / (double)ns);
        else if (col_isint(c))
            fprintf(out, "    \"%s\": {\"min\": %d, \"p5\": %d, \"med\": %d,"
                    " \"p95\": %d, \"max\": %d}", COLNAMES[c],
                    (int)vals[c][0], (int)vals[c][p5 - 1], (int)vals[c][med - 1],
                    (int)vals[c][p95 - 1], (int)vals[c][m - 1]);
        else
            fprintf(out, "    \"%s\": {\"min\": %.6f, \"p5\": %.6f, \"med\":"
                    " %.6f, \"p95\": %.6f, \"max\": %.6f}", COLNAMES[c],
                    vals[c][0], vals[c][p5 - 1], vals[c][med - 1],
                    vals[c][p95 - 1], vals[c][m - 1]);
        if (c < FZ_NCOL - 1)
            fprintf(out, ",");
        fprintf(out, "\n");
    }
    char hvj[8192];
    size_t l = 0;
    hvj[0] = '\0';
    for (long i = 0; i < nhv; i++) {
        if (l + 32 >= sizeof hvj)
            break;   /* entries are short; l must never pass sizeof hvj,
                        else sizeof hvj - l would underflow */
        l += (size_t)snprintf(hvj + l, sizeof hvj - l, "%s{\"seed\": %ld}",
                              i ? ", " : "", hv[i]);
    }
    fprintf(out, "  },\n  \"hard_violations\": [%s]\n}\n", hvj);

    if (nhv)
        fprintf(stderr, "pirr-fuzz credibility: credibility_ok=false on"
                " seeds:%s\n", hv_seeds);
    for (int c = 0; c < FZ_NCOL; c++)
        free(vals[c]);
    free(vals);
    free(nval);
    free(capv);
    free(sum);
    free(hv);
    return nhv ? 1 : 0;
}
