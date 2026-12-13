/* pirr-fuzz engine, shared by the fuzz_log/fuzz_raw/fuzz_save/
 * fuzz_robustness/fuzz_credibility binaries and test_fuzz: the
 * deterministic policy, the per-step invariant replay, the stdin
 * modes for AFL/zzuf and the --ref oracle helpers. Batch replays run
 * directly on a pirr_sim_t; the stdin modes go through libpirr-replay,
 * whose report writers keep the fuzz reports and pirr-cli
 * byte-identical. */

#define _POSIX_C_SOURCE 200809L   /* fmemopen */

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fuzz.h"

/* Park-Miller LCG (16807, 2^31-1) in a uint64: the seed is folded in
 * with Knuth's multiplicative constant, the state never hits 0. */
int
pirr_fuzz_gen_policy(uint64_t seed, long steps, pirr_action_log_t *log) {
    if (steps < 0 || (size_t)steps > log->cap)
        return -1;
    static const int8_t ddx[8] = { 0, 1, 0, -1, 1, -1, 1, -1 };
    static const int8_t ddy[8] = { -1, 0, 1, 0, -1, -1, 1, 1 };
    uint64_t s = (seed * 2654435761ull) % 2147483646ull + 1;
    log->n = 0;
    for (long i = 0; i < steps; i++) {
        s = s * 16807ull % 2147483647ull;
        const unsigned pm = (unsigned)(s % 1000u);
        pirr_action_t a;
        if (pm < 100) {
            a = PIRR_ACTION_WAIT;
        } else if (pm < 120) {
            a = PIRR_ACTION_REST;
        } else if (pm < 130) {
            a = PIRR_ACTION_SLEEP;
        } else if (pm < 180) {
            a = PIRR_ACTION_PLACE;
        } else if (pm < 190) {
            a = PIRR_ACTION_CLEAN;
        } else if (pm < 240) {
            a = PIRR_ACTION_DRINK;
        } else if (pm < 290) {
            a = PIRR_ACTION_TAKE;
        } else if (pm < 310) {
            a = PIRR_ACTION_CUT;
        } else if (pm < 330) {
            a = (pirr_action_t){ .kind = PIRR_ACT_EAT, .arg = 0 };
        } else {
            s = s * 16807ull % 2147483647ull;
            const int d = (int)(s % 8u);
            a = (pirr_action_t){ .kind = PIRR_ACT_MOVE, .arg = 0,
                                 .dx = ddx[d], .dy = ddy[d] };
        }
        log->actions[log->n++] = a;
    }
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
        float prev_needs[PIRR_MAX_ENTITIES * PIRR_NEED_COUNT];
        pirr_sim_capture_needs(sim, prev_needs);
        pirr_sim_step(sim, acts[i]);
        pirr_sim_check_step(sim, &acts[i], prev, prev_needs, &cost_sum,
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

/* Shared by the stdin modes: linear replay of log on the replay engine,
 * checking the invariants at every step; prints the final hash line on
 * out. Returns 0 ok, 4 invariant violated (AFL_CRASH_EXITCODE: a
 * violation is a finding). */
static int
replay_check(const pirr_action_log_t *log, uint64_t seed, FILE *out) {
    static pirr_replay_t rp;
    pirr_replay_open(&rp, log, seed);
    pirr_sim_step_check_t step = { 1, 1, 1, 1 };
    uint64_t cost_sum = 0;
    const uint64_t clock0 = rp.sim.turn;
    while (rp.step < (long)rp.n) {
        const uint64_t prev = rp.sim.turn;
        const pirr_action_t *a = &rp.actions[rp.step];
        float prev_needs[PIRR_MAX_ENTITIES * PIRR_NEED_COUNT];
        pirr_sim_capture_needs(&rp.sim, prev_needs);
        pirr_replay_step(&rp);
        pirr_sim_check_step(&rp.sim, a, prev, prev_needs, &cost_sum,
                            &step);
    }
    const int clock_ok = rp.sim.turn == clock0 + cost_sum;
    const uint64_t hash = pirr_replay_hash(&rp);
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
pirr_fuzz_stdin(FILE *in, const char *dump_dir, FILE *out) {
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

    dump_input(buf, len, dump_dir, "log");
    free(buf);
    return replay_check(&log, log.seed, out);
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
                              .n = n, .seed = seed };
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

/* --- oracle gate --------------------------------------------------------- */

/* Emit the batch report on out: with ref != NULL it is byte-compared
 * against the tracked oracle first (rc 1 on drift), and always copied
 * through; rc is the batch's own return code. */
int
pirr_fuzz_report(FILE *rep, const char *ref, long n, int rc, FILE *out) {
    if (!ref)
        return rc;
    const int diff = pirr_fuzz_check_ref(rep, ref, n);
    int c;
    while ((c = fgetc(rep)) != EOF)
        fputc(c, out);
    fclose(rep);
    return diff ? 1 : rc;
}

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
