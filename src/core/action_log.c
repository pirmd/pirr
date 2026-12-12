#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "action_log.h"

/* The 8 move directions, shared by parse and format. */
static const struct { int8_t dx, dy; const char *dir; } dirs[] = {
    { 0, -1, "N" }, { 1, 0, "E" }, { 0, 1, "S" }, { -1, 0, "W" },
    { 1, -1, "NE" }, { -1, -1, "NW" }, { 1, 1, "SE" }, { -1, 1, "SW" },
};

/* 1 if line is exactly the magic header (trailing LF or EOF), else 0. */
static int
check_header(const char *line) {
    assert(line);
    return strcmp(line, PIRR_ACTION_LOG_MAGIC "\n") == 0 ||
           strcmp(line, PIRR_ACTION_LOG_MAGIC) == 0;
}

int
pirr_action_log_parse(const char *line, pirr_action_t *out) {
    assert(line && out);
    if (strchr(line, '\r'))   /* LF-only format: a CR is CRLF damage */
        return -1;

    while (*line == ' ' || *line == '\t')
        line++;
    if (*line == '\0' || *line == '\n' || *line == '\r' || *line == '#')
        return 0;

    char word[32], arg[32], extra[2];
    const int n = sscanf(line, "%31s %31s %1s", word, arg, extra);
    if (n < 1 || n > 2)   /* n == 3: trailing garbage after the second token */
        return -1;

    for (int k = PIRR_ACT_WAIT; k < PIRR_ACT_COUNT; k++) {
        if (k == PIRR_ACT_EAT)   /* takes an arg, below */
            continue;
        if (n == 1 && strcmp(word, pirr_act_kind_name((uint8_t)k)) == 0) {
            *out = (pirr_action_t){ .kind = (uint8_t)k };
            return 1;
        }
    }
    if (n != 2)   /* the remaining actions (eat, move) take exactly one arg */
        return -1;
    if (strcmp(word, pirr_act_kind_name(PIRR_ACT_EAT)) == 0) {
        char *end = NULL;
        const long v = strtol(arg, &end, 10);
        if (end == arg || *end != '\0' || v < 0 || v > 255)
            return -1;
        *out = (pirr_action_t){ .kind = PIRR_ACT_EAT, .arg = (uint8_t)v };
        return 1;
    }
    if (strcmp(word, pirr_act_kind_name(PIRR_ACT_MOVE)) == 0) {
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
    return fmt(buf, cap, "%s", pirr_act_kind_name(a->kind));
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

/* Read one line into buf (cap bytes incl. NUL). Returns the line
 * length, -1 on EOF before any byte, -2 when the line does not fit
 * (the tail would be re-read as a new line and could parse as a valid
 * action), -3 on an embedded NUL byte (it would silently truncate the
 * line to a C string and the prefix would parse). */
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

pirr_action_log_err_t
pirr_action_log_load(FILE *f, pirr_action_log_t *log) {
    assert(f && log && log->actions && log->cap > 0);
    log->n = 0;
    log->have_seed = 0;
    log->seed = 0;
    log->err_line[0] = '\0';

    char line[256];
    long r = read_line(f, line, sizeof(line));
    if (r < 0 || !check_header(line))
        return PIRR_ACTION_LOG_E_HEADER;

    while ((r = read_line(f, line, sizeof(line))) != -1) {
        if (r < 0) {   /* -2 overlong, -3 embedded NUL */
            snprintf(log->err_line, sizeof(log->err_line), "%s%s", line,
                     r == -3 ? " <embedded NUL>" : " <line too long>");
            return PIRR_ACTION_LOG_E_LINE;
        }
        pirr_action_t a;
        const int pr = pirr_action_log_parse(line, &a);
        if (pr < 0) {
            snprintf(log->err_line, sizeof(log->err_line), "%s", line);
            return PIRR_ACTION_LOG_E_LINE;
        }
        if (pr == 1) {
            if (log->n >= log->cap)
                return PIRR_ACTION_LOG_E_CAP;
            log->actions[log->n++] = a;
        } else {
            const char *p = line;
            while (*p == ' ' || *p == '\t')
                p++;
            if (strncmp(p, "# seed ", 7) == 0) {
                if (log->have_seed) {   /* one seed line per log */
                    snprintf(log->err_line, sizeof(log->err_line), "%s", line);
                    return PIRR_ACTION_LOG_E_LINE;
                }
                if (r < 8) {   /* "# seed " with no value at all */
                    snprintf(log->err_line, sizeof(log->err_line), "%s", line);
                    return PIRR_ACTION_LOG_E_LINE;
                }
                errno = 0;
                char *end = NULL;
                const uint64_t v = strtoull(p + 7, &end, 10);
                if (p[7] < '0' || p[7] > '9' || errno == ERANGE ||
                    (*end != '\0' && *end != '\n')) {
                    /* bad or overflowing # seed, not a silent max; the
                     * digit test keeps out the sign strtoull accepts */
                    snprintf(log->err_line, sizeof(log->err_line), "%s", line);
                    return PIRR_ACTION_LOG_E_LINE;
                }
                log->seed = v;
                log->have_seed = 1;
            }
        }
    }
    return PIRR_ACTION_LOG_OK;
}

pirr_action_log_err_t
pirr_action_log_load_path(const char *path, pirr_action_log_t *log) {
    FILE *f = fopen(path, "r");
    if (!f)
        return PIRR_ACTION_LOG_E_OPEN;
    const pirr_action_log_err_t e = pirr_action_log_load(f, log);
    fclose(f);
    return e;
}
