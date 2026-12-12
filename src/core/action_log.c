#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "action_log.h"

/* The log grammar's kind words, indexed by pirr_act_kind_t: parse
 * matches them, format writes them back. NONE never appears in a log;
 * MOVE and EAT carry their arg on the same line. */
static const char *const act_words[PIRR_ACT_COUNT] = {
    "none", "move", "wait", "place", "drink", "take", "cut", "eat",
    "rest", "sleep", "clean",
};

/* The 8 move directions, shared by parse and format. */
static const struct { int8_t dx, dy; const char *dir; } dirs[] = {
    { 0, -1, "N" }, { 1, 0, "E" }, { 0, 1, "S" }, { -1, 0, "W" },
    { 1, -1, "NE" }, { -1, -1, "NW" }, { 1, 1, "SE" }, { -1, 1, "SW" },
};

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

    for (int k = PIRR_ACT_WAIT; k < PIRR_ACT_COUNT; k++) {
        if (k == PIRR_ACT_EAT)   /* takes an arg, below */
            continue;
        if (n == 1 && strcmp(word, act_words[k]) == 0) {
            *out = (pirr_action_t){ .kind = (uint8_t)k };
            return 1;
        }
    }
    if (n != 2)   /* the remaining actions (eat, move) take exactly one arg */
        return -1;
    if (strcmp(word, act_words[PIRR_ACT_EAT]) == 0) {
        char *end = NULL;
        const long v = strtol(arg, &end, 10);
        if (end == arg || *end != '\0' || v < 0 || v > 255)
            return -1;
        *out = (pirr_action_t){ .kind = PIRR_ACT_EAT, .arg = (uint8_t)v };
        return 1;
    }
    if (strcmp(word, act_words[PIRR_ACT_MOVE]) == 0) {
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
    if (a->kind == PIRR_ACT_NONE || a->kind >= PIRR_ACT_COUNT)
        return -1;
    if (a->kind == PIRR_ACT_MOVE) {
        for (size_t i = 0; i < sizeof dirs / sizeof dirs[0]; i++)
            if (a->dx == dirs[i].dx && a->dy == dirs[i].dy)
                return fmt(buf, cap, "move %s", dirs[i].dir);
        return -1;
    }
    if (a->kind == PIRR_ACT_EAT)
        return fmt(buf, cap, "eat %u", (unsigned)a->arg);
    return fmt(buf, cap, "%s", act_words[a->kind]);
}

/* Read one line into buf (cap bytes incl. NUL). Returns the line length,
 * -1 on EOF before any byte, -2 when the line does not fit (overlong: the
 * tail would be re-read as a new line and could parse as a valid action,
 * so the line is rejected), -3 on an embedded NUL byte (fgets would stop
 * at it and silently parse the prefix). */
static long
read_line(FILE *f, char *buf, size_t cap) {
    size_t n = 0;
    int c = EOF;
    while ((c = fgetc(f)) != EOF) {
        if (c == '\0') {
            buf[n] = '\0';
            return -3;
        }
        if (n + 1 >= cap) {
            buf[cap - 1] = '\0';
            return -2;
        }
        buf[n++] = (char)c;
        if (c == '\n')
            break;
    }
    if (n == 0 && c == EOF)
        return -1;
    buf[n] = '\0';
    return (long)n;
}

pirr_alog_err_t
pirr_action_log_load(FILE *f, pirr_action_log_t *log) {
    assert(f && log && log->actions && log->cap > 0);
    log->n = 0;
    log->have_seed = 0;
    log->seed = 0;
    log->err_line[0] = '\0';

    char line[256];
    long r = read_line(f, line, sizeof(line));
    if (r < 0 || !pirr_action_log_check_header(line))
        return PIRR_ALOG_E_HEADER;

    while ((r = read_line(f, line, sizeof(line))) != -1) {
        if (r < 0) {   /* -2 overlong, -3 embedded NUL */
            snprintf(log->err_line, sizeof(log->err_line), "%s%s", line,
                     r == -3 ? " <embedded NUL>" : " <line too long>");
            return PIRR_ALOG_E_LINE;
        }
        pirr_action_t a;
        const int pr = pirr_action_log_parse(line, &a);
        if (pr < 0) {
            snprintf(log->err_line, sizeof(log->err_line), "%s", line);
            return PIRR_ALOG_E_LINE;
        }
        if (pr == 1) {
            if (log->n >= log->cap)
                return PIRR_ALOG_E_CAP;
            log->actions[log->n++] = a;
        } else {
            const char *p = line;
            while (*p == ' ' || *p == '\t')
                p++;
            if (strncmp(p, "# seed ", 7) == 0) {
                errno = 0;
                char *end = NULL;
                const uint64_t v = strtoull(p + 7, &end, 0);
                if (errno == ERANGE || end == p + 7 ||
                    (*end != '\0' && *end != '\n')) {
                    /* malformed or overflowing # seed, not a silent max */
                    snprintf(log->err_line, sizeof(log->err_line), "%s", line);
                    return PIRR_ALOG_E_LINE;
                }
                log->seed = v;
                log->have_seed = 1;
            }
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
