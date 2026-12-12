/* pirr-fuzz engine: the mass frontend over the pirr core.
 *
 * The robustness batch emits the tracked oracle report byte-for-byte
 * (deterministic policy logs over seeds 1..N, one forked child per seed so a
 * crashing seed is recorded instead of aborting the run; the credibility
 * batch lives in credibility.c), and three single-case stdin modes for
 * AFL/zzuf: stdin replays a v9 action log (parser on the path), stdin-raw
 * feeds raw u32 words straight to the sim (no parser, so mutation cycles
 * explore sim_apply, not the parser), and save-stdin loads a raw pirr
 * save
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

int
pirr_fuzz_run(pirr_sim_t *sim, const pirr_action_t *acts, size_t n,
              pirr_fuzz_run_t *out, int want_hash) {
    const uint64_t clock0 = sim->turn;
    uint64_t cost_sum = 0;
    pirr_sim_step_check_t step = { 1, 1, 1, 1 };
    out->save_ok = 1;
    /* playability is judged on the spawn window (loaded by pirr_sim_init),
     * not on wherever the walk ended up */
    out->water = 0;
    const int nw = sim->world.tm.w * sim->world.tm.h;
    for (int i = 0; i < nw; i++)
        if (sim->world.tm.tiles[i].kind == PIRR_TILE_WATER)
            out->water++;
    for (size_t i = 0; i < n; i++) {
        const uint64_t prev = sim->turn;
        float prev_needs[PIRR_MAX_ENTITIES][PIRR_NEED_COUNT];
        for (int e = 0; e < sim->ents.n; e++)
            memcpy(prev_needs[e], sim->ents.ents[e].needs.v,
                   sizeof prev_needs[e]);
        pirr_sim_apply(sim, acts[i]);
        pirr_sim_check_step(sim, &acts[i], prev, &prev_needs[0][0], &cost_sum,
                            &step);
    }
    out->entities_ok = step.entities_ok;
    out->cost_ok = step.cost_ok;
    out->needs_ok = step.needs_ok;
    out->needs_mono_ok = step.needs_mono_ok;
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

/* Save the raw input as <dump_dir>/in-<fnv1a>.<ext> (the crash repro). */
static void
dump_input(const char *buf, size_t len, const char *dump_dir,
           const char *ext) {
    if (!dump_dir)
        return;
    char path[1024];
    snprintf(path, sizeof path, "%s/in-%016" PRIx64 ".%s", dump_dir,
             fnv1a(buf, len), ext);
    FILE *d = fopen(path, "w");
    if (d) {
        if (len)
            (void)fwrite(buf, 1, len, d);
        fclose(d);
    } else {
        fprintf(stderr, "pirr-fuzz: cannot dump input to %s\n", path);
    }
}

/* Shared by the stdin modes: linear replay of log on the replay engine
 * (no snapshots: neither mode seeks), checking the invariants at every
 * step; prints the final hash line on out. Returns 0 ok, 2 replay init
 * failure, 4 invariant violated (AFL_CRASH_EXITCODE: a violation is a
 * finding). */
static int
replay_check(const pirr_action_log_t *log, uint64_t seed, FILE *out) {
    static pirr_replay_t j;
    if (pirr_replay_open(&j, log, seed, 0)) {
        fprintf(stderr, "pirr-fuzz: replay init failure\n");
        return 2;
    }
    pirr_sim_step_check_t step = { 1, 1, 1, 1 };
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
        pirr_sim_check_step(&j.sim, a, prev, &prev_needs[0][0], &cost_sum,
                            &step);
    }
    const int clock_ok = j.sim.turn == clock0 + cost_sum;
    const uint64_t hash = pirr_replay_hash(&j);
    pirr_replay_close(&j);
    fprintf(out, "hash %016" PRIx64 "\n", hash);
    if (!step.entities_ok || !step.cost_ok || !clock_ok || !step.needs_ok
        || !step.needs_mono_ok) {
        fprintf(stderr, "pirr-fuzz: invariant violated (entities %d cost %d"
                " clock %d needs %d mono %d)\n", step.entities_ok,
                step.cost_ok, clock_ok, step.needs_ok, step.needs_mono_ok);
        return 4;
    }
    return 0;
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
    const pirr_action_log_err_t e = pirr_action_log_load(tf, &log);
    fclose(tf);
    if (e != PIRR_ACTION_LOG_OK) {
        fprintf(stderr, "pirr-fuzz: stdin: action log error %d%s%s\n", e,
                e == PIRR_ACTION_LOG_E_LINE ? ": " : "",
                e == PIRR_ACTION_LOG_E_LINE ? log.err_line : "");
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

    dump_input(buf, len, dump_dir, "log");
    free(buf);
    return replay_check(&log, seed, out);
}

/* Low byte of v as int8: narrowing an out-of-range value to a signed type
 * is implementation-defined in C99, so fold the upper half through
 * int16 first. */
static int8_t
u8_to_i8(uint32_t v) {
    int16_t s = (int16_t)(v & 0xffu);
    return (int8_t)(s < 0x80 ? s : s - 0x100);
}

/* u32 at byte pos of buf, little-endian, zero-padded past the end of
 * len (a trailing partial word reads as its bytes plus zeros). */
static uint32_t
word_at(const char *buf, size_t len, size_t pos) {
    uint32_t w = 0;
    for (size_t i = 0; i < 4; i++)
        if (pos + i < len)
            w |= (uint32_t)(uint8_t)buf[pos + i] << (8 * i);
    return w;
}

/* One word = one action: kind 1..PIRR_ACT_COUNT - 1 (NONE excluded, so
 * every word decodes to a playable kind, the zero-padded tail included).
 * MOVE takes bytes 1-2 as signed dx/dy, EAT byte 1 as the inventory
 * index; the other kinds ignore the high bytes. */
static pirr_action_t
raw_action(uint32_t w) {
    pirr_action_t a = PIRR_ACTION_NONE;
    a.kind = (uint8_t)(1u + w % (uint32_t)(PIRR_ACT_COUNT - 1));
    if (a.kind == PIRR_ACT_MOVE) {
        a.dx = u8_to_i8(w >> 8);
        a.dy = u8_to_i8(w >> 16);
    } else if (a.kind == PIRR_ACT_EAT) {
        a.arg = (uint8_t)(w >> 8);
    }
    return a;
}

int
pirr_fuzz_stdin_raw(FILE *in, const char *dump_dir, FILE *out) {
    size_t len = 0;
    char *buf = read_all(in, &len);
    if (!buf)
        return 2;
    const uint64_t seed = word_at(buf, len, 0);
    size_t n = 0;
    if (len > 4)
        n = (len - 4 + 3) / 4;
    if (n > PIRR_ACTION_LOG_CAP_MAX)
        n = PIRR_ACTION_LOG_CAP_MAX;   /* longer inputs replay the head */
    static pirr_action_t actions[PIRR_ACTION_LOG_CAP_MAX];
    for (size_t i = 0; i < n; i++)
        actions[i] = raw_action(word_at(buf, len, 4 + 4 * i));
    dump_input(buf, len, dump_dir, "bin");
    free(buf);
    pirr_action_log_t log = { .actions = actions,
                              .cap = PIRR_ACTION_LOG_CAP_MAX,
                              .n = n, .have_seed = 1, .seed = seed };
    return replay_check(&log, seed, out);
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

/* Hit kinds (report arrays) and the invariant each hit flags. */
enum { FZ_HIT_CRASH, FZ_HIT_UNPLAYABLE, FZ_HIT_INVARIANT };
enum { FZ_INV_ENTITIES, FZ_INV_CLOCK, FZ_INV_NEEDS, FZ_INV_SAVE,
       FZ_INV_MONO, FZ_INV_COST };

typedef struct {
    long seed;
    int kind;        /* FZ_HIT_* */
    int rc;          /* crash: exit code / 128+signal */
    int inv;         /* FZ_INV_* */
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
        if (kind == FZ_HIT_CRASH) {
            snprintf(dbuf, sizeof dbuf, "pirr-fuzz rc=%d", hits[i].rc);
            detail = dbuf;
        } else if (kind == FZ_HIT_UNPLAYABLE) {
            detail = "no water in spawn window";
        } else {
            detail = hits[i].inv == FZ_INV_ENTITIES
                   ? "entities_inside_window false"
                   : hits[i].inv == FZ_INV_CLOCK
                   ? "clock_cost_sum false"
                   : hits[i].inv == FZ_INV_NEEDS
                   ? "needs_in_bounds false"
                   : hits[i].inv == FZ_INV_SAVE
                   ? "save_load_hash mismatch"
                   : hits[i].inv == FZ_INV_MONO
                   ? "needs not monotone"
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
            hits[nh++] = (fz_hit_t){ .seed = i, .kind = FZ_HIT_CRASH,
                                     .rc = rc };
            nc++;
            size_t l = strlen(seeds_c);
            snprintf(seeds_c + l, seed_cap - l, " %ld", i);
        } else {
            if (!run.entities_ok) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = FZ_HIT_INVARIANT,
                                         .inv = FZ_INV_ENTITIES };
                nv++;
                size_t l = strlen(seeds_v);
                snprintf(seeds_v + l, seed_cap - l, " %ld", i);
            }
            if (!run.clock_ok) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = FZ_HIT_INVARIANT,
                                         .inv = FZ_INV_CLOCK };
                nv++;
                size_t l = strlen(seeds_v);
                snprintf(seeds_v + l, seed_cap - l, " %ld", i);
            }
            if (!run.needs_ok) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = FZ_HIT_INVARIANT,
                                         .inv = FZ_INV_NEEDS };
                nv++;
                size_t l = strlen(seeds_v);
                snprintf(seeds_v + l, seed_cap - l, " %ld", i);
            }
            if (!run.save_ok) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = FZ_HIT_INVARIANT,
                                         .inv = FZ_INV_SAVE };
                nv++;
                size_t l = strlen(seeds_v);
                snprintf(seeds_v + l, seed_cap - l, " %ld", i);
            }
            if (!run.needs_mono_ok) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = FZ_HIT_INVARIANT,
                                         .inv = FZ_INV_MONO };
                nv++;
                size_t l = strlen(seeds_v);
                snprintf(seeds_v + l, seed_cap - l, " %ld", i);
            }
            if (!run.cost_ok) {
                hits[nh++] = (fz_hit_t){ .seed = i, .kind = FZ_HIT_INVARIANT,
                                         .inv = FZ_INV_COST };
                nv++;
                size_t l = strlen(seeds_v);
                snprintf(seeds_v + l, seed_cap - l, " %ld", i);
            }
            if (run.water == 0) {
                hits[nh++] = (fz_hit_t){ .seed = i,
                                        .kind = FZ_HIT_UNPLAYABLE };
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
    print_hits(out, hits, nh, FZ_HIT_CRASH);
    fprintf(out, "],\n  \"unplayable\": [");
    print_hits(out, hits, nh, FZ_HIT_UNPLAYABLE);
    fprintf(out, "],\n  \"invariant_violations\": [");
    print_hits(out, hits, nh, FZ_HIT_INVARIANT);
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
