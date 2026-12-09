#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fuzz.h"

static void
usage(const char *prog, FILE *out) {
    fprintf(out,
            "usage: %s stdin [--seed N]\n"
            "       %s stdin-raw\n"
            "       %s save-stdin\n"
            "       %s log SEED [STEPS]\n"
            "       %s robustness [N] [STEPS] [--ref ORACLE.json]\n"
            "       %s credibility [N] [--runs] [--ref ORACLE.json]\n"
            "env:   PIRR_FUZZ_DUMP=dir (stdin modes: dump the input first)\n"
            "exit:  0 ok, 1 crashes/hard violations/--ref drift, 2 usage,\n"
            "       3 log/save error, 4 invariant violated (stdin modes;\n"
            "       set AFL_CRASH_EXITCODE=4 for afl-fuzz)\n",
            prog, prog, prog, prog, prog, prog);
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

/* Run a batch report into rep (stdout, or a tmpfile when an oracle ref is
 * given); the report is always copied to out, and with ref != NULL it is
 * byte-compared against the tracked oracle first (rc 1 on drift). */
static int
finish_batch(FILE *rep, const char *ref, long n, int rc, FILE *out) {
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
main(int argc, char **argv) {
    const char *slash = strrchr(argv[0], '/');
    const char *prog = slash ? slash + 1 : argv[0];

    if (argc < 2) {
        usage(prog, stderr);
        return 2;
    }
    const char *cmd = argv[1];

    if (strcmp(cmd, "stdin") == 0) {
        uint64_t seed = 0;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
                if (parse_u64(argv[++i], &seed)) {
                    usage(prog, stderr);
                    return 2;
                }
            } else {
                usage(prog, stderr);
                return 2;
            }
        }
        return pirr_fuzz_stdin(stdin, seed, getenv("PIRR_FUZZ_DUMP"), stdout);
    }
    if (strcmp(cmd, "stdin-raw") == 0) {
        if (argc != 2) {
            usage(prog, stderr);
            return 2;
        }
        return pirr_fuzz_stdin_raw(stdin, getenv("PIRR_FUZZ_DUMP"), stdout);
    }
    if (strcmp(cmd, "save-stdin") == 0) {
        if (argc != 2) {
            usage(prog, stderr);
            return 2;
        }
        return pirr_fuzz_save_stdin(stdin, stdout);
    }
    if (strcmp(cmd, "log") == 0) {
        if (argc < 3 || argc > 4) {
            usage(prog, stderr);
            return 2;
        }
        uint64_t seed;
        long steps = PIRR_FUZZ_DEFAULT_STEPS;
        if (parse_u64(argv[2], &seed)) {
            usage(prog, stderr);
            return 2;
        }
        if (argc == 4 && parse_long(argv[3], 0, &steps)) {
            usage(prog, stderr);
            return 2;
        }
        return pirr_fuzz_print_policy_log(seed, steps, stdout) ? 2 : 0;
    }
    if (strcmp(cmd, "robustness") == 0) {
        long n = PIRR_FUZZ_DEFAULT_N, steps = PIRR_FUZZ_DEFAULT_STEPS;
        const char *ref = NULL;
        int pos = 0;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--ref") == 0 && i + 1 < argc)
                ref = argv[++i];
            else if (pos == 0 && parse_long(argv[i], 1, &n) == 0)
                pos = 1;
            else if (pos == 1 && parse_long(argv[i], 1, &steps) == 0)
                pos = 2;
            else {
                usage(prog, stderr);
                return 2;
            }
        }
        FILE *rep = stdout;
        if (ref) {
            rep = tmpfile();
            if (!rep)
                return 2;
        }
        return finish_batch(rep, ref, n,
                            pirr_fuzz_robustness(n, steps, rep), stdout);
    }
    if (strcmp(cmd, "credibility") == 0) {
        long n = PIRR_FUZZ_DEFAULT_M;
        int runs = 0;
        const char *ref = NULL;
        int pos = 0;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--runs") == 0)
                runs = 1;
            else if (strcmp(argv[i], "--ref") == 0 && i + 1 < argc)
                ref = argv[++i];
            else if (pos == 0 && parse_long(argv[i], 1, &n) == 0)
                pos = 1;
            else {
                usage(prog, stderr);
                return 2;
            }
        }
        FILE *rep = stdout;
        if (ref) {
            rep = tmpfile();
            if (!rep)
                return 2;
        }
        return finish_batch(rep, ref, n,
                            pirr_fuzz_credibility(n, runs, rep), stdout);
    }
    if (strcmp(cmd, "-h") == 0 || strcmp(cmd, "--help") == 0) {
        usage(prog, stdout);
        return 0;
    }
    usage(prog, stderr);
    return 2;
}
