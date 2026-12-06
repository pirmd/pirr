/* test_fuzz - pirr-fuzz engine: the deterministic policy log (recorded
 * byte-vector + print/load round-trip), the direct-vs-replay-engine hash
 * agreement with per-step invariants, the stdin mode (valid + garbage),
 * and the batch reports on small N over tmpfiles. */

#define _POSIX_C_SOURCE 200809L   /* mkstemp, fdopen, unlink */

#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "pirr.h"
#include "replay.h"
#include "fuzz.h"

static pirr_action_t buf[PIRR_ACTION_LOG_CAP_MAX];

/* The first actions of the seed-7 policy log, recorded 2026-12-05
 * (byte-identical to the original awk gen_log driver). */
static const char *const POLICY7[] = {
    "place", "move N", "move SW", "move W", "move SE", "move S",
    "wait", "rest", "move S", "move W",
};

static void
check_policy(void) {
    pirr_action_log_t log = { .actions = buf, .cap = PIRR_ACTION_LOG_CAP_MAX };
    assert(pirr_fuzz_gen_policy(7, 256, &log) == 0);
    assert(log.n == 256 && log.have_seed && log.seed == 7);
    char line[64];
    for (size_t i = 0; i < sizeof POLICY7 / sizeof *POLICY7; i++) {
        assert(pirr_action_log_format(&log.actions[i], line, sizeof line) > 0);
        assert(strcmp(line, POLICY7[i]) == 0);
    }
    /* print + load round-trip: the same actions come back */
    FILE *f = tmpfile();
    assert(f);
    assert(pirr_fuzz_print_policy_log(7, 256, f) == 0);
    rewind(f);
    static pirr_action_t buf2[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t log2 = { .actions = buf2,
                               .cap = PIRR_ACTION_LOG_CAP_MAX };
    assert(pirr_action_log_load(f, &log2) == PIRR_ALOG_OK);
    fclose(f);
    assert(log2.n == log.n && log2.have_seed && log2.seed == 7);
    for (size_t i = 0; i < log.n; i++)
        assert(log2.actions[i].kind == log.actions[i].kind
               && log2.actions[i].arg == log.actions[i].arg
               && log2.actions[i].dx == log.actions[i].dx
               && log2.actions[i].dy == log.actions[i].dy);
    printf("ok: policy log seed 7 (256 actions, print/load round-trip)\n");
}

static void
check_run_vs_replay(void) {
    pirr_action_log_t log = { .actions = buf, .cap = PIRR_ACTION_LOG_CAP_MAX };
    assert(pirr_fuzz_gen_policy(3, 512, &log) == 0);
    static pirr_world_buffers_t wbuf;
    pirr_sim_t sim;
    pirr_sim_init(&sim, 3, &wbuf);
    pirr_fuzz_run_t run;
    assert(pirr_fuzz_run(&sim, log.actions, log.n, &run) == 0);
    assert(run.entities_ok && run.clock_ok && run.needs_ok);
    assert(run.hash == pirr_sim_hash(&sim));
    /* the replay engine on the same log must land on the same hash */
    pirr_replay_t j;
    assert(pirr_replay_open(&j, &log, 3) == 0);
    while (j.pos < (long)j.n)
        pirr_replay_step(&j);
    assert(pirr_replay_hash(&j) == run.hash);
    pirr_replay_close(&j);
    printf("ok: run seed 3 (512 actions) hash %016" PRIx64
           ", invariants ok\n", run.hash);
}

static void
check_stdin(void) {
    FILE *f = tmpfile();
    assert(f);
    assert(pirr_fuzz_print_policy_log(11, 64, f) == 0);
    rewind(f);
    FILE *out = tmpfile();
    assert(out);
    assert(pirr_fuzz_stdin(f, 0, NULL, out) == 0);
    fclose(f);
    rewind(out);
    char line[64];
    assert(fgets(line, sizeof line, out));
    assert(strncmp(line, "hash ", 5) == 0);
    fclose(out);
    /* garbage input: log parse error, rc 3 */
    FILE *bad = tmpfile();
    assert(bad);
    fputs("garbage\n", bad);
    rewind(bad);
    FILE *out2 = tmpfile();
    assert(out2);
    assert(pirr_fuzz_stdin(bad, 0, NULL, out2) == 3);
    fclose(bad);
    fclose(out2);
    printf("ok: stdin mode (valid rc 0, garbage rc 3)\n");
}

static void
check_batch(void) {
    char line[256];
    FILE *out = tmpfile();
    assert(out);
    assert(pirr_fuzz_robustness(4, 64, out) == 0);
    rewind(out);
    int saw_fmt = 0, saw_empty_crashes = 0;
    while (fgets(line, sizeof line, out)) {
        if (strstr(line, "\"format\": \"pirr-fuzz-robustness v1\""))
            saw_fmt = 1;
        if (strstr(line, "\"crashes\": []"))
            saw_empty_crashes = 1;
    }
    fclose(out);
    assert(saw_fmt && saw_empty_crashes);

    out = tmpfile();
    assert(out);
    assert(pirr_fuzz_credibility(3, 0, out) == 0);
    rewind(out);
    int saw_cfmt = 0, saw_hv = 0, saw_no_runs = 1;
    while (fgets(line, sizeof line, out)) {
        if (strstr(line, "\"format\": \"pirr-fuzz-credibility v6\""))
            saw_cfmt = 1;
        if (strstr(line, "\"hard_violations\": []"))
            saw_hv = 1;
        if (strstr(line, "\"runs\""))
            saw_no_runs = 0;
    }
    fclose(out);
    assert(saw_cfmt && saw_hv && saw_no_runs);

    /* exploratory mode: v5 with the per-seed runs[] */
    out = tmpfile();
    assert(out);
    assert(pirr_fuzz_credibility(2, 1, out) == 0);
    rewind(out);
    int saw_v5 = 0, saw_runs = 0;
    while (fgets(line, sizeof line, out)) {
        if (strstr(line, "\"format\": \"pirr-fuzz-credibility v5\""))
            saw_v5 = 1;
        if (strstr(line, "\"runs\": ["))
            saw_runs = 1;
    }
    fclose(out);
    assert(saw_v5 && saw_runs);
    printf("ok: batch reports robustness(4,64) credibility(3) + runs mode\n");
}

static void
check_ref(void) {
    FILE *rep = tmpfile();
    assert(rep);
    assert(pirr_fuzz_robustness(4, 64, rep) == 0);
    /* no ref / missing file: silently skipped */
    assert(pirr_fuzz_check_ref(rep, NULL, 4) == 0);
    assert(pirr_fuzz_check_ref(rep, "/nonexistent-pirr-oracle.json", 4) == 0);
    /* the report itself as oracle: match, then one flipped byte = drift,
     * and an oracle recorded with another seed count = skipped */
    char path[] = "/tmp/pirr-test-ref.XXXXXX";
    const int fd = mkstemp(path);
    assert(fd >= 0);
    FILE *ref = fdopen(fd, "w+b");
    assert(ref);
    rewind(rep);
    int c;
    while ((c = fgetc(rep)) != EOF)
        fputc(c, ref);
    fflush(ref);
    assert(pirr_fuzz_check_ref(rep, path, 4) == 0);
    assert(pirr_fuzz_check_ref(rep, path, 999) == 0);
    rewind(ref);
    fputc('X', ref);
    fflush(ref);
    assert(pirr_fuzz_check_ref(rep, path, 4) == 1);
    fclose(ref);
    unlink(path);
    fclose(rep);
    printf("ok: --ref oracle gate (match / drift / seed-count skip)\n");
}

int
main(void) {
    check_policy();
    check_run_vs_replay();
    check_stdin();
    check_batch();
    check_ref();
    printf("test_fuzz: all ok\n");
    return 0;
}
