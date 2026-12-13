/* Robustness oracle batch: seeds 1..N under the deterministic policy
 * (fuzz.h), one forked child per seed so a crashing seed is recorded,
 * not fatal. Emits the tracked pirr-fuzz-robustness v2 report
 * byte-for-byte (oracle: golden/robustness.json); `log SEED` prints the
 * policy log for a standalone repro. */

#define _POSIX_C_SOURCE 200809L   /* fork, pipe, waitpid, alarm */

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "fuzz.h"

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

/* stderr summary of one hit kind (not part of the oracle report). */
static void
warn_hits(const fz_hit_t *hits, long nh, int kind, const char *what) {
    int any = 0;
    for (long i = 0; i < nh; i++)
        if (hits[i].kind == kind) {
            if (!any)
                fprintf(stderr, "pirr-fuzz: %s on seeds:", what);
            fprintf(stderr, " %ld", hits[i].seed);
            any = 1;
        }
    if (any)
        fputc('\n', stderr);
}

static int
robustness(long n, long steps, FILE *out) {
    if (n < 1 || steps < 1 || steps > (long)PIRR_ACTION_LOG_CAP_MAX)
        return 2;
    /* max 8 hits per seed: 6 invariant violations + 1 unplayable (a crash
     * records 1 hit and skips the rest) */
    fz_hit_t *hits = malloc((size_t)n * 8 * sizeof *hits);
    if (!hits)
        return 2;
    long nh = 0, nc = 0, nu = 0, nv = 0;

    for (long i = 1; i <= n; i++) {
        int fd[2];
        if (pipe(fd)) {
            free(hits);
            return 2;
        }
        const pid_t pid = fork();
        if (pid == 0) {
            /* child: one seed, direct replay */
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
        } else {
            const int ok[6] = { run.entities_ok, run.clock_ok, run.needs_ok,
                                run.save_ok, run.needs_mono_ok,
                                run.cost_ok };
            for (int k = 0; k < 6; k++)
                if (!ok[k]) {
                    hits[nh++] = (fz_hit_t){ .seed = i,
                                             .kind = FZ_HIT_INVARIANT,
                                             .inv = k };
                    nv++;
                }
            if (run.water == 0) {
                hits[nh++] = (fz_hit_t){ .seed = i,
                                        .kind = FZ_HIT_UNPLAYABLE };
                nu++;
            }
        }
    }

    fprintf(out, "{\n  \"format\": \"pirr-fuzz-robustness v2\",\n");
    fprintf(out, "  \"seeds\": %ld, \"steps_per_seed\": %ld,\n", n, steps);
    fprintf(out, "  \"policy\": \"park-miller lcg walk 8 directions (10%%"
            " wait, 2%% rest, 1%% sleep, 5%% place, 1%% clean, 5%% drink,"
            " 5%% take, 2%% cut, 2%% eat), action log v9"
            " (repro: fuzz/fuzz_robustness log SEED)\",\n");
    fprintf(out, "  \"summary\": {\"crashes\": %ld, \"unplayable\": %ld,"
            " \"invariant_violations\": %ld},\n",
            nc, nu, nv);
    fprintf(out, "  \"crashes\": [");
    print_hits(out, hits, nh, FZ_HIT_CRASH);
    fprintf(out, "],\n  \"unplayable\": [");
    print_hits(out, hits, nh, FZ_HIT_UNPLAYABLE);
    fprintf(out, "],\n  \"invariant_violations\": [");
    print_hits(out, hits, nh, FZ_HIT_INVARIANT);
    fprintf(out, "]\n}\n");

    warn_hits(hits, nh, FZ_HIT_CRASH, "robustness: crashes");
    warn_hits(hits, nh, FZ_HIT_UNPLAYABLE,
              "robustness: unplayable (no water in spawn window)");
    warn_hits(hits, nh, FZ_HIT_INVARIANT, "robustness: invariant_violations");
    free(hits);
    return nc ? 1 : 0;
}

static void
usage(const char *prog) {
    fprintf(stderr,
            "usage: %s [N] [STEPS] [--ref ORACLE.json]\n"
            "       %s log SEED [STEPS]\n"
            "exit:  0 ok, 1 crashes/--ref drift, 2 usage\n",
            prog, prog);
}

static int
parse_u64(const char *s, uint64_t *out) {
    char *end = NULL;
    const uint64_t v = strtoull(s, &end, 0);
    if (end == s || *end != '\0')
        return -1;
    *out = v;
    return 0;
}

static int
parse_long(const char *s, long lo, long *out) {
    char *end = NULL;
    const long v = strtol(s, &end, 0);
    if (end == s || *end != '\0' || v < lo)
        return -1;
    *out = v;
    return 0;
}

int
main(int argc, char **argv) {
    const char *slash = strrchr(argv[0], '/');
    const char *prog = slash ? slash + 1 : argv[0];

    if (argc > 1 && strcmp(argv[1], "log") == 0) {
        if (argc < 3 || argc > 4) {
            usage(prog);
            return 2;
        }
        uint64_t seed;
        long steps = PIRR_FUZZ_ROB_STEPS;
        if (parse_u64(argv[2], &seed)) {
            usage(prog);
            return 2;
        }
        if (argc == 4 && parse_long(argv[3], 0, &steps)) {
            usage(prog);
            return 2;
        }
        return pirr_fuzz_print_policy_log(seed, steps, stdout) ? 2 : 0;
    }
    long n = PIRR_FUZZ_ROB_N, steps = PIRR_FUZZ_ROB_STEPS;
    const char *ref = NULL;
    int pos = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--ref") == 0 && i + 1 < argc)
            ref = argv[++i];
        else if (pos == 0 && parse_long(argv[i], 1, &n) == 0)
            pos = 1;
        else if (pos == 1 && parse_long(argv[i], 1, &steps) == 0)
            pos = 2;
        else {
            usage(prog);
            return 2;
        }
    }
    FILE *rep = stdout;
    if (ref) {
        rep = tmpfile();
        if (!rep)
            return 2;
    }
    return pirr_fuzz_report(rep, ref, n, robustness(n, steps, rep), stdout);
}
