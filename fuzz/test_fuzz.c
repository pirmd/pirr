/* test_fuzz - pirr-fuzz engine: the deterministic policy log (recorded
 * byte-vector + print/load round-trip), the direct-vs-replay-engine hash
 * agreement with per-step invariants, the stdin mode (valid + garbage),
 * the stdin-raw mode (all kinds, zero-padded tail, dump), save-stdin
 * (valid, garbage, rejected need), and the batch reports on small N over
 * tmpfiles. */

#define _POSIX_C_SOURCE 200809L   /* mkstemp, fdopen, mkdtemp, unlink */

#include <assert.h>
#include <dirent.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "pirr.h"
#include "replay.h"
#include "fuzz.h"

static pirr_action_t buf[PIRR_ACTION_LOG_CAP_MAX];

/* The first actions of the seed-7 policy log. */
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
    assert(pirr_action_log_load(f, &log2) == PIRR_ACTION_LOG_OK);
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
    assert(pirr_fuzz_run(&sim, log.actions, log.n, &run, 1) == 0);
    assert(run.entities_ok && run.clock_ok && run.needs_ok);
    assert(run.hash == pirr_sim_hash(&sim));
    /* the replay engine on the same log must land on the same hash */
    static pirr_replay_t j;
    assert(pirr_replay_open(&j, &log, 3, 1) == 0);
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

    /* exploratory mode: v7 with the full per-seed report in runs[] */
    out = tmpfile();
    assert(out);
    assert(pirr_fuzz_credibility(2, 1, out) == 0);
    rewind(out);
    int saw_v7 = 0, saw_runs = 0, saw_hash = 0;
    while (fgets(line, sizeof line, out)) {
        if (strstr(line, "\"format\": \"pirr-fuzz-credibility v7\""))
            saw_v7 = 1;
        if (strstr(line, "\"runs\": ["))
            saw_runs = 1;
        if (strstr(line, "\"hash\": \""))
            saw_hash = 1;
    }
    fclose(out);
    assert(saw_v7 && saw_runs && saw_hash);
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

/* Feed text to the stdin mode; returns its exit code. */
static int
stdin_rc(const char *text, size_t len, uint64_t seed, const char *dump) {
    FILE *f = tmpfile();
    assert(f);
    if (len && fwrite(text, 1, len, f) != len)
        assert(0);
    rewind(f);
    FILE *out = tmpfile();
    assert(out);
    const int rc = pirr_fuzz_stdin(f, seed, dump, out);
    fclose(f);
    fclose(out);
    return rc;
}

static void
check_edge_seeds(void) {
    static const uint64_t edge[] = { 0, UINT64_MAX };
    for (size_t s = 0; s < sizeof edge / sizeof *edge; s++) {
        pirr_action_log_t log = { .actions = buf,
                                  .cap = PIRR_ACTION_LOG_CAP_MAX };
        assert(pirr_fuzz_gen_policy(edge[s], 256, &log) == 0);
        static pirr_world_buffers_t wbuf;
        pirr_sim_t sim;
        pirr_sim_init(&sim, edge[s], &wbuf);
        pirr_fuzz_run_t run;
        assert(pirr_fuzz_run(&sim, log.actions, log.n, &run, 1) == 0);
        assert(run.entities_ok && run.cost_ok && run.clock_ok
               && run.needs_ok && run.needs_mono_ok && run.save_ok);
        printf("ok: edge seed %" PRIu64 " (256 actions) hash %016" PRIx64
               ", invariants ok\n", edge[s], run.hash);
    }
}

static void
check_stdin_cases(void) {
    const char *crlf = "pirr-action-log v9\r\nwait\n";
    const char *bad_act = "pirr-action-log v9\nfly\n";
    const char *ovf =
        "pirr-action-log v9\n# seed 99999999999999999999999\nwait\n";
    const char nul[] = "pirr-action-log v9\nwait\0wait\n";
    const char *padded = "pirr-action-log v9\n  # seed 42\nwait\n";
    assert(stdin_rc(crlf, strlen(crlf), 0, NULL) == 3);
    assert(stdin_rc("", 0, 0, NULL) == 3);
    assert(stdin_rc(bad_act, strlen(bad_act), 0, NULL) == 3);
    assert(stdin_rc(ovf, strlen(ovf), 0, NULL) == 3);
    assert(stdin_rc(nul, sizeof nul - 1, 0, NULL) == 3);
    assert(stdin_rc(padded, strlen(padded), 0, NULL) == 0);
    /* --seed conflicting with the log's "# seed" -> rc 2; matching -> 0 */
    FILE *f = tmpfile();
    assert(f);
    assert(pirr_fuzz_print_policy_log(7, 8, f) == 0);
    rewind(f);
    FILE *out = tmpfile();
    assert(out);
    assert(pirr_fuzz_stdin(f, 5, NULL, out) == 2);
    rewind(f);
    assert(pirr_fuzz_stdin(f, 7, NULL, out) == 0);
    fclose(f);
    fclose(out);
    /* PIRR_FUZZ_DUMP: the raw input is saved under the dump dir */
    char dir[] = "/tmp/pirr-fuzz-dump.XXXXXX";
    assert(mkdtemp(dir));
    const char *ok = "pirr-action-log v9\nwait\n";
    assert(stdin_rc(ok, strlen(ok), 0, dir) == 0);
    DIR *d = opendir(dir);
    assert(d);
    struct dirent *de;
    char path[256];
    int found = 0;
    while ((de = readdir(d)))
        if (strncmp(de->d_name, "in-", 3) == 0) {
            snprintf(path, sizeof path, "%s/%s", dir, de->d_name);
            found = 1;
        }
    closedir(d);
    assert(found);
    assert(unlink(path) == 0);
    assert(rmdir(dir) == 0);
    printf("ok: stdin edge cases (crlf/empty/bad/overflow/NUL rc 3, padded"
           " seed rc 0, --seed conflict rc 2, dump written)\n");
}

/* Feed bytes to the stdin-raw mode; returns its exit code, and stores
 * the printed hash line (when any) in hash_out. */
static int
stdin_raw_rc(const void *bytes, size_t len, const char *dump,
             char *hash_out) {
    FILE *f = tmpfile();
    assert(f);
    if (len && fwrite(bytes, 1, len, f) != len)
        assert(0);
    rewind(f);
    FILE *out = tmpfile();
    assert(out);
    const int rc = pirr_fuzz_stdin_raw(f, dump, out);
    fclose(f);
    if (hash_out) {
        rewind(out);
        if (!fgets(hash_out, 32, out))
            hash_out[0] = '\0';
    }
    fclose(out);
    return rc;
}

static void
put32(uint8_t *p, uint32_t w) {
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(w >> (8 * i));
}

static void
check_stdin_raw(void) {
    /* seed word + one word per playable kind (1..PIRR_ACT_COUNT - 1),
     * high bytes set: MOVE gets dx = dy = -1, EAT gets arg 255 (failed
     * eat on an empty inventory) */
    uint8_t in[4 + (PIRR_ACT_COUNT - 1) * 4];
    put32(in, 42);
    for (uint32_t k = 0; k < (uint32_t)(PIRR_ACT_COUNT - 1); k++)
        put32(in + 4 + 4 * k, k | 0xff00u | 0xff0000u | 0x37000000u);
    char h1[32], h2[32];
    assert(stdin_raw_rc(in, sizeof in, NULL, h1) == 0);
    assert(stdin_raw_rc(in, sizeof in, NULL, h2) == 0);
    assert(strcmp(h1, h2) == 0 && strncmp(h1, "hash ", 5) == 0);

    /* a trailing partial word is zero-padded: 5 bytes after the seed
     * word replay the same stream as those bytes padded to a full word */
    static const uint8_t tail[] = { 1, 2, 3, 4, 5 };
    static const uint8_t padded[] = { 1, 2, 3, 4, 5, 0, 0, 0 };
    uint8_t a[4 + sizeof tail], b[4 + sizeof padded];
    put32(a, 7);
    put32(b, 7);
    memcpy(a + 4, tail, sizeof tail);
    memcpy(b + 4, padded, sizeof padded);
    assert(stdin_raw_rc(a, sizeof a, NULL, h1) == 0);
    assert(stdin_raw_rc(b, sizeof b, NULL, h2) == 0);
    assert(strcmp(h1, h2) == 0);

    /* a partial seed word zero-pads the same way: 1 byte = seed 42 */
    static const uint8_t one[] = { 42 };
    static const uint8_t four[] = { 42, 0, 0, 0 };
    assert(stdin_raw_rc(one, sizeof one, NULL, h1) == 0);
    assert(stdin_raw_rc(four, sizeof four, NULL, h2) == 0);
    assert(strcmp(h1, h2) == 0);

    /* empty input: seed 0, zero actions, hash of the initial state */
    assert(stdin_raw_rc("", 0, NULL, h1) == 0);
    assert(strncmp(h1, "hash ", 5) == 0);

    /* PIRR_FUZZ_DUMP: the raw input is saved as <dump_dir>/in-*.bin */
    char dir[] = "/tmp/pirr-fuzz-dump.XXXXXX";
    assert(mkdtemp(dir));
    assert(stdin_raw_rc(in, sizeof in, dir, NULL) == 0);
    DIR *d = opendir(dir);
    assert(d);
    struct dirent *de;
    char path[256];
    int found = 0;
    while ((de = readdir(d)))
        if (strncmp(de->d_name, "in-", 3) == 0
            && strstr(de->d_name, ".bin")) {
            snprintf(path, sizeof path, "%s/%s", dir, de->d_name);
            found = 1;
        }
    closedir(d);
    assert(found);
    assert(unlink(path) == 0);
    assert(rmdir(dir) == 0);
    printf("ok: stdin-raw (kinds 1..%d deterministic, zero-padded tail and"
           " seed word, empty input, dump written)\n", PIRR_ACT_COUNT - 1);
}

static void
check_determinism(void) {
    FILE *a = tmpfile(), *b = tmpfile();
    assert(a && b);
    assert(pirr_fuzz_robustness(8, 64, a) == 0);
    assert(pirr_fuzz_robustness(8, 64, b) == 0);
    rewind(a);
    rewind(b);
    int c1, c2;
    do {
        c1 = fgetc(a);
        c2 = fgetc(b);
        assert(c1 == c2);
    } while (c1 != EOF);
    fclose(a);
    fclose(b);
    printf("ok: robustness(8,64) report deterministic (byte-compare)\n");
}

static void
check_log_cap(void) {
    pirr_action_t small[2];
    pirr_action_log_t l2 = { .actions = small, .cap = 2 };
    FILE *f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\nwait\nwait\nwait\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &l2) == PIRR_ACTION_LOG_E_CAP);
    fclose(f);
    printf("ok: action log E_CAP on caller-buffer overflow\n");
}

static void
check_save_stdin(void) {
    pirr_action_log_t log = { .actions = buf, .cap = PIRR_ACTION_LOG_CAP_MAX };
    assert(pirr_fuzz_gen_policy(5, 32, &log) == 0);
    static pirr_world_buffers_t wbuf;
    pirr_sim_t sim;
    pirr_sim_init(&sim, 5, &wbuf);
    pirr_fuzz_run_t run;
    assert(pirr_fuzz_run(&sim, log.actions, log.n, &run, 1) == 0);
    FILE *sf = tmpfile();
    assert(sf);
    assert(pirr_sim_save(&sim, sf) == RLK_OK);
    rewind(sf);
    FILE *out = tmpfile();
    assert(out);
    assert(pirr_fuzz_save_stdin(sf, out) == 0);
    rewind(out);
    char line[64];
    assert(fgets(line, sizeof line, out));
    uint64_t h = 0;
    assert(sscanf(line, "hash %" SCNx64, &h) == 1);
    assert(h == run.hash);
    fclose(sf);
    fclose(out);
    /* garbage save -> rc 3 */
    FILE *bad = tmpfile();
    assert(bad);
    fputs("not a save", bad);
    rewind(bad);
    FILE *out2 = tmpfile();
    assert(out2);
    assert(pirr_fuzz_save_stdin(bad, out2) == 3);
    fclose(bad);
    fclose(out2);
    /* a need float outside [0,1] is a load error (rc 3), not an
     * invariant violation: first need at offset 36 (8 hdr + 8 seed +
     * 8 turn + 4 n + 4 x + 4 y), little-endian 2.0f */
    FILE *bad2 = tmpfile();
    assert(bad2);
    assert(pirr_sim_save(&sim, bad2) == RLK_OK);
    assert(fseek(bad2, 36, SEEK_SET) == 0);
    assert(fputc(0x00, bad2) != EOF);
    assert(fputc(0x00, bad2) != EOF);
    assert(fputc(0x00, bad2) != EOF);
    assert(fputc(0x40, bad2) != EOF);
    rewind(bad2);
    FILE *out3 = tmpfile();
    assert(out3);
    assert(pirr_fuzz_save_stdin(bad2, out3) == 3);
    fclose(bad2);
    fclose(out3);
    printf("ok: save-stdin mode (valid rc 0 + hash match, garbage and"
           " bad-needs rc 3)\n");
}

int
main(void) {
    check_policy();
    check_run_vs_replay();
    check_stdin();
    check_batch();
    check_ref();
    check_edge_seeds();
    check_stdin_cases();
    check_stdin_raw();
    check_determinism();
    check_log_cap();
    check_save_stdin();
    printf("test_fuzz: all ok\n");
    return 0;
}
