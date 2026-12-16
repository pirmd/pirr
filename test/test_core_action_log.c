/* Action log format: parse, format, load and their error codes. */

#define _POSIX_C_SOURCE 200809L   /* mkstemp, fdopen, unlink */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "pirr.h"

/* Action log parsing. */
static void
test_action_log_parse(void) {
    pirr_action_t a;
    assert(pirr_action_log_parse("move N\n", &a) == 1);
    assert(a.kind == PIRR_ACT_MOVE && a.dx == 0 && a.dy == -1);
    assert(pirr_action_log_parse("move E", &a) == 1 && a.dx == 1 && a.dy == 0);
    assert(pirr_action_log_parse("move NE", &a) == 1 && a.dx == 1 && a.dy == -1);
    assert(pirr_action_log_parse("move SW", &a) == 1 && a.dx == -1 && a.dy == 1);
    assert(pirr_action_log_parse("move nE", &a) == -1);   /* case-sensitive */
    assert(pirr_action_log_parse("wait", &a) == 1 && a.kind == PIRR_ACT_WAIT);
    assert(pirr_action_log_parse("  wait  \n", &a) == 1);
    assert(pirr_action_log_parse("# comment\n", &a) == 0);
    assert(pirr_action_log_parse("\n", &a) == 0);
    assert(pirr_action_log_parse("place\n", &a) == 1 && a.kind == PIRR_ACT_PLACE);
    assert(pirr_action_log_parse("place x", &a) == -1);
    assert(pirr_action_log_parse("wait x", &a) == -1);
    assert(pirr_action_log_parse("jump", &a) == -1);
    assert(pirr_action_log_parse("move X", &a) == -1);
    assert(pirr_action_log_parse("move N junk", &a) == -1);
    assert(pirr_action_log_parse("move", &a) == -1);
    assert(pirr_action_log_parse("drink\n", &a) == 1 && a.kind == PIRR_ACT_DRINK);
    assert(pirr_action_log_parse("take", &a) == 1 && a.kind == PIRR_ACT_TAKE);
    assert(pirr_action_log_parse("cut", &a) == 1 && a.kind == PIRR_ACT_CUT);
    assert(pirr_action_log_parse("eat 0\n", &a) == 1 && a.kind == PIRR_ACT_EAT &&
           a.arg == 0);
    assert(pirr_action_log_parse("eat 12", &a) == 1 && a.arg == 12);
    assert(pirr_action_log_parse("eat", &a) == -1);
    assert(pirr_action_log_parse("eat x", &a) == -1);
    assert(pirr_action_log_parse("eat 256", &a) == -1);
    assert(pirr_action_log_parse("eat 1 x", &a) == -1);
    assert(pirr_action_log_parse("drink x", &a) == -1);
    assert(pirr_action_log_parse("rest\n", &a) == 1 && a.kind == PIRR_ACT_REST);
    assert(pirr_action_log_parse("sleep\n", &a) == 1 && a.kind == PIRR_ACT_SLEEP);
    assert(pirr_action_log_parse("sleep x", &a) == -1);
    assert(pirr_action_log_parse("rest 1", &a) == -1);
    assert(pirr_action_log_parse("clean\n", &a) == 1 && a.kind == PIRR_ACT_CLEAN);
    assert(pirr_action_log_parse("clean x", &a) == -1);
    assert(pirr_action_log_parse("wait\r\n", &a) == -1);   /* LF-only */
    assert(pirr_action_log_parse("move N\r\n", &a) == -1);
    assert(pirr_action_log_parse("# c\r\n", &a) == -1);
}

/* Action format: parse(format(a)) == a for every valid action. */
static void
test_action_log_format_roundtrip(void) {
    static const pirr_action_t acts[] = {
        PIRR_ACTION_WAIT, PIRR_ACTION_PLACE, PIRR_ACTION_DRINK,
        PIRR_ACTION_TAKE, PIRR_ACTION_CUT, PIRR_ACTION_REST,
        PIRR_ACTION_SLEEP, PIRR_ACTION_CLEAN,
        { .kind = PIRR_ACT_EAT, .arg = 0 },
        { .kind = PIRR_ACT_EAT, .arg = 255 },
        { .kind = PIRR_ACT_MOVE, .dx = 0, .dy = -1 },   /* N */
        { .kind = PIRR_ACT_MOVE, .dx = 1, .dy = 0 },    /* E */
        { .kind = PIRR_ACT_MOVE, .dx = 0, .dy = 1 },    /* S */
        { .kind = PIRR_ACT_MOVE, .dx = -1, .dy = 0 },   /* W */
        { .kind = PIRR_ACT_MOVE, .dx = 1, .dy = -1 },    /* NE */
        { .kind = PIRR_ACT_MOVE, .dx = -1, .dy = -1 },   /* NW */
        { .kind = PIRR_ACT_MOVE, .dx = 1, .dy = 1 },    /* SE */
        { .kind = PIRR_ACT_MOVE, .dx = -1, .dy = 1 },    /* SW */
    };
    for (size_t i = 0; i < sizeof acts / sizeof acts[0]; i++) {
        char buf[32], line[40];
        const int n = pirr_action_log_format(&acts[i], buf, sizeof buf);
        assert(n > 0 && (size_t)n < sizeof buf);
        char small[8];
        assert(pirr_action_log_format(&acts[i], small, (size_t)n) == -1);
        snprintf(line, sizeof line, "%s\n", buf);
        pirr_action_t back;
        assert(pirr_action_log_parse(line, &back) == 1);
        assert(memcmp(&back, &acts[i], sizeof back) == 0);
    }
    pirr_action_t none = PIRR_ACTION_NONE;
    char buf[32];
    assert(pirr_action_log_format(&none, buf, sizeof buf) == -1);
    pirr_action_t bad = { .kind = PIRR_ACT_MOVE, .dx = 2, .dy = 0 };
    assert(pirr_action_log_format(&bad, buf, sizeof buf) == -1);
}

/* Whole-log loader: header check, seed comment, action count, and each
 * error code (bad header, missing seed, malformed line with err_line,
 * cap exceeded). */
static void
test_action_log_load(void) {
    static pirr_action_t acts[4];
    pirr_action_log_t log = { .actions = acts, .cap = 4 };
    FILE *f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 42\n\nmove N\nwait\n# c\nmove NE\n",
          f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_OK);
    fclose(f);
    assert(log.n == 3 && log.seed == 42);
    assert(acts[0].kind == PIRR_ACT_MOVE && acts[0].dy == -1);
    assert(acts[1].kind == PIRR_ACT_WAIT && acts[2].kind == PIRR_ACT_MOVE &&
           acts[2].dx == 1 && acts[2].dy == -1);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v8\nwait\n", f);
    rewind(f);
    log.n = 99;
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_HEADER);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\njump\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    assert(strstr(log.err_line, "jump") != NULL);
    fclose(f);

    /* malformed "# seed" lines are rejected, not silently read as seed 0 */
    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed abc\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    assert(strstr(log.err_line, "# seed abc") != NULL);
    fclose(f);

    /* a log without any "# seed N" line is rejected: the format
     * mandates the seed */
    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\nwait\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_SEED);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed \n", f);  /* space then LF */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed ", f);   /* no value, no LF */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    assert(strstr(log.err_line, "# seed") != NULL);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 12x\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed -1\n", f);  /* no sign wrap */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 0x2a\n", f);  /* decimal only */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed +1\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 1\n# seed 2\n", f);  /* one seed line */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 052\nwait\n", f);  /* not octal */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_OK);
    assert(log.seed == 52 && log.n == 1);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 42\r\n", f);   /* LF-only format */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\nwait\r\n", f);         /* CR in an action line */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\r\nwait\n", f);        /* CRLF header rejected */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_HEADER);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9 junk\nwait\n", f);     /* junk after the magic */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_HEADER);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("move N\n", f);                            /* header must be magic */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_HEADER);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\nwait\nwait\nwait\nwait\nwait\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_CAP);
    fclose(f);

    /* an overlong line is rejected, not split into re-parsed fragments
     * ("wait" + padding would parse as a valid wait, the tail as drink) */
    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\nwait", f);
    for (int i = 0; i < 300; i++)
        fputc(' ', f);
    fputs("drink\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    assert(strstr(log.err_line, "wait") != NULL);
    fclose(f);

    /* a final line without trailing newline still loads */
    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 1\nwait", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_OK);
    assert(log.n == 1 && acts[0].kind == PIRR_ACT_WAIT);
    fclose(f);
}

/* The path loader opens, loads and closes by itself; an unopenable path
 * is its own error code. */
static void
test_action_log_load_path(void) {
    static pirr_action_t acts[4];
    pirr_action_log_t log = { .actions = acts, .cap = 4 };
    char path[] = "/tmp/pirr-load-path-XXXXXX";
    const int fd = mkstemp(path);
    assert(fd >= 0);
    FILE *f = fdopen(fd, "w");
    assert(f);
    int rc = fputs("pirr-action-log v9\n# seed 42\nmove N\nwait\n", f);
    assert(rc >= 0);
    rc = fclose(f);
    assert(rc == 0);
    assert(pirr_action_log_load_path(path, &log) == PIRR_ACTION_LOG_OK);
    assert(log.n == 2 && log.seed == 42);
    assert(acts[0].kind == PIRR_ACT_MOVE && acts[1].kind == PIRR_ACT_WAIT);
    assert(unlink(path) == 0);
    assert(pirr_action_log_load_path(path, &log) == PIRR_ACTION_LOG_E_OPEN);
}

int
main(void) {
    test_action_log_parse();
    test_action_log_format_roundtrip();
    test_action_log_load();
    test_action_log_load_path();
    printf("test_core_action_log OK\n");
    return 0;
}
