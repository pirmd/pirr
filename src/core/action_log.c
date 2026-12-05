#include <assert.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "action_log.h"

int
pirr_action_log_check_header(const char *line) {
    assert(line);
    return strcmp(line, PIRR_ACTION_LOG_MAGIC "\n") == 0 ||
           strcmp(line, PIRR_ACTION_LOG_MAGIC) == 0;
}

int
pirr_action_log_parse(const char *line, pirr_action_t *out) {
    assert(line && out);

    while (*line == ' ' || *line == '\t')
        line++;
    if (*line == '\0' || *line == '\n' || *line == '\r' || *line == '#')
        return 0;

    char word[32], arg[32], extra[2];
    const int n = sscanf(line, "%31s %31s %1s", word, arg, extra);
    if (n < 1 || n > 2)   /* n == 3: trailing garbage after the 2nd token */
        return -1;

    static const struct { const char *word; pirr_action_t act; } simple[] = {
        { "wait",  PIRR_ACTION_WAIT  },
        { "place", PIRR_ACTION_PLACE },
        { "drink", PIRR_ACTION_DRINK },
        { "take",  PIRR_ACTION_TAKE  },
        { "cut",   PIRR_ACTION_CUT   },
        { "rest",  PIRR_ACTION_REST  },
        { "sleep", PIRR_ACTION_SLEEP },
        { "clean", PIRR_ACTION_CLEAN },
    };
    for (size_t i = 0; i < sizeof simple / sizeof simple[0]; i++)
        if (n == 1 && strcmp(word, simple[i].word) == 0) {
            *out = simple[i].act;
            return 1;
        }
    if (n != 2)   /* the remaining actions (eat, move) take exactly one arg */
        return -1;
    if (strcmp(word, "eat") == 0) {
        char *end = NULL;
        const long v = strtol(arg, &end, 10);
        if (end == arg || *end != '\0' || v < 0 || v > 255)
            return -1;
        *out = (pirr_action_t){ .kind = PIRR_ACT_EAT, .arg = (uint8_t)v };
        return 1;
    }
    if (strcmp(word, "move") == 0) {
        static const struct { const char *dir; int8_t dx, dy; } dirs[] = {
            { "N", 0, -1 }, { "E", 1, 0 }, { "S", 0, 1 }, { "W", -1, 0 },
            { "NE", 1, -1 }, { "NW", -1, -1 }, { "SE", 1, 1 }, { "SW", -1, 1 },
        };
        for (size_t i = 0; i < sizeof dirs / sizeof dirs[0]; i++)
            if (strcmp(arg, dirs[i].dir) == 0) {
                *out = (pirr_action_t){ PIRR_ACT_MOVE, 0,
                                        dirs[i].dx, dirs[i].dy };
                return 1;
            }
        return -1;
    }
    return -1;
}

/* vsnprintf wrapper: -1 when the formatted line does not fit (NUL incl.). */
static int
fmt(char *buf, size_t cap, const char *format, ...) {
    va_list ap;
    va_start(ap, format);
    const int n = vsnprintf(buf, cap, format, ap);
    va_end(ap);
    return (n < 0 || (size_t)n >= cap) ? -1 : n;
}

int
pirr_action_log_format(const pirr_action_t *a, char *buf, size_t cap) {
    assert(a && buf);
    /* simple[] is indexed by kind (MOVE and EAT are handled separately). */
    static const char *const simple[] = {
        "", "?", "wait", "place", "drink", "take", "cut", "?", "rest",
        "sleep", "clean",
    };
    if (a->kind == PIRR_ACT_NONE)
        return -1;
    if (a->kind == PIRR_ACT_MOVE) {
        static const struct { int8_t dx, dy; const char *dir; } dirs[] = {
            { 0, -1, "N" }, { 1, 0, "E" }, { 0, 1, "S" }, { -1, 0, "W" },
            { 1, -1, "NE" }, { -1, -1, "NW" }, { 1, 1, "SE" }, { -1, 1, "SW" },
        };
        for (size_t i = 0; i < sizeof dirs / sizeof dirs[0]; i++)
            if (a->dx == dirs[i].dx && a->dy == dirs[i].dy)
                return fmt(buf, cap, "move %s", dirs[i].dir);
        return -1;
    }
    if (a->kind == PIRR_ACT_EAT)
        return fmt(buf, cap, "eat %u", (unsigned)a->arg);
    return fmt(buf, cap, "%s", simple[a->kind]);
}

pirr_alog_err_t
pirr_action_log_load(FILE *f, pirr_action_log_t *log) {
    assert(f && log && log->actions && log->cap > 0);
    log->n = 0;
    log->have_seed = 0;
    log->seed = 0;
    log->err_line[0] = '\0';

    char line[256];
    if (!fgets(line, sizeof(line), f) ||
        !pirr_action_log_check_header(line))
        return PIRR_ALOG_E_HEADER;

    while (fgets(line, sizeof(line), f)) {
        const size_t len = strlen(line);
        if (len == sizeof(line) - 1 && line[len - 1] != '\n') {
            /* Buffer full without a newline: the tail of an overlong line
             * would be re-read as a new line and could parse as a valid
             * action ("wait" + padding) -- reject the line instead. */
            snprintf(log->err_line, sizeof(log->err_line), "%s", line);
            return PIRR_ALOG_E_LINE;
        }
        pirr_action_t a;
        const int r = pirr_action_log_parse(line, &a);
        if (r < 0) {
            snprintf(log->err_line, sizeof(log->err_line), "%s", line);
            return PIRR_ALOG_E_LINE;
        }
        if (r == 1) {
            if (log->n >= log->cap)
                return PIRR_ALOG_E_CAP;
            log->actions[log->n++] = a;
        } else if (strncmp(line, "# seed ", 7) == 0) {
            char *end = NULL;
            const uint64_t v = strtoull(line + 7, &end, 0);
            if (end == line + 7 || (*end != '\0' && *end != '\n')) {
                snprintf(log->err_line, sizeof(log->err_line), "%s", line);
                return PIRR_ALOG_E_LINE;   /* malformed # seed, not a silent 0 */
            }
            log->seed = v;
            log->have_seed = 1;
        }
    }
    return PIRR_ALOG_OK;
}

pirr_alog_err_t
pirr_action_log_load_path(const char *path, pirr_action_log_t *log) {
    FILE *f = path ? fopen(path, "r") : stdin;
    if (!f)
        return PIRR_ALOG_E_OPEN;
    const pirr_alog_err_t lr = pirr_action_log_load(f, log);
    if (f != stdin)
        fclose(f);
    return lr;
}

void
pirr_action_log_stats(const pirr_action_log_t *log,
                      pirr_action_log_stats_t *st) {
    assert(log && st);
    memset(st, 0, sizeof *st);
    st->n = (long)log->n;
    for (size_t i = 0; i < log->n; i++) {
        const pirr_action_t *a = &log->actions[i];
        assert(a->kind <= PIRR_ACT_CLEAN);
        st->by_kind[a->kind]++;
        st->nominal += pirr_action_cost(a);
        if (a->kind == PIRR_ACT_MOVE)
            st->moves[(a->dy + 1) * 3 + (a->dx + 1)]++;
    }
}

long
pirr_action_log_common_prefix(const pirr_action_log_t *a,
                              const pirr_action_log_t *b) {
    assert(a && b);
    const long n = (long)(a->n < b->n ? a->n : b->n);
    long i = 0;
    while (i < n &&
           memcmp(&a->actions[i], &b->actions[i], sizeof(pirr_action_t)) == 0)
        i++;
    return i;
}

int
pirr_action_log_fork(const pirr_action_log_t *src, long k,
                     const pirr_action_t *extra, size_t n_extra, FILE *out) {
    assert(src && out);
    if (k < 0 || k > (long)src->n)
        return -1;
    if (fprintf(out, "%s\n", PIRR_ACTION_LOG_MAGIC) < 0)
        return -1;
    if (src->have_seed && fprintf(out, "# seed %" PRIu64 "\n", src->seed) < 0)
        return -1;
    char line[32];
    for (long i = 0; i < k; i++) {
        if (pirr_action_log_format(&src->actions[i], line, sizeof line) < 0)
            return -1;
        if (fprintf(out, "%s\n", line) < 0)
            return -1;
    }
    for (size_t i = 0; i < n_extra; i++) {
        if (pirr_action_log_format(&extra[i], line, sizeof line) < 0)
            return -1;
        if (fprintf(out, "%s\n", line) < 0)
            return -1;
    }
    return ferror(out) ? -1 : 0;
}
