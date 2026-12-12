#ifndef PIRR_ACTION_LOG_H
#define PIRR_ACTION_LOG_H

/* The text action log, format v9: the magic "pirr-action-log v9" on the
 * first line, then one action per line, LF only (any CR byte is
 * rejected as malformed). A line is a bare action word, "move DIR"
 * (N E S W NE NW SE SW) or "eat INDEX"; blank lines and '#' comments
 * are ignored, and one "# seed N" comment line (N unsigned decimal)
 * carries the replay seed. Words and costs: action.h; format history:
 * doc/devel.md. Any new action or changed semantics bumps the version
 * and the magic. */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "action.h"

#define PIRR_ACTION_LOG_MAGIC "pirr-action-log v9"

/* Standard log cap: every action buffer in the binaries is sized by it. */
#define PIRR_ACTION_LOG_CAP_MAX (1u << 20)

/* Load result codes. */
typedef enum {
    PIRR_ACTION_LOG_OK = 0,
    PIRR_ACTION_LOG_E_HEADER,   /* missing or invalid magic header */
    PIRR_ACTION_LOG_E_LINE,     /* malformed action line (see err_line) */
    PIRR_ACTION_LOG_E_CAP,      /* more actions than cap */
    PIRR_ACTION_LOG_E_OPEN,     /* path cannot be opened for reading */
} pirr_action_log_err_t;

/* Whole-log loader state. Caller sets actions + cap before the call; the
 * rest is filled by pirr_action_log_load. */
typedef struct {
    pirr_action_t *actions;   /* caller-provided buffer */
    size_t n;                 /* out: number of actions read */
    size_t cap;               /* capacity of actions, in entries */
    int    have_seed;         /* out: a "# seed N" comment was read */
    uint64_t seed;            /* out: that seed */
    char   err_line[256];     /* out: offending line */
} pirr_action_log_t;

/* Parse one log line into out.
 * Returns 1 on action, 0 on blank/comment line, -1 on malformed line. */
int pirr_action_log_parse(const char *line, pirr_action_t *out);

/* Format one action as a log line (no trailing newline) into buf.
 * Returns the number of characters written (excluding the NUL), or -1 if
 * buf is too small. Round-trip: parse(format(a)) == a for valid actions. */
int pirr_action_log_format(const pirr_action_t *a, char *buf, size_t cap);

/* Fork a log: write header + "# seed" (when present) + the first k actions
 * of src + n_extra extra actions to out, as an ordinary v9 log (readable
 * by any consumer). src is never mutated. Returns 0, -1 on bad k or
 * write error. */
int pirr_action_log_fork(const pirr_action_log_t *src, long k,
                         const pirr_action_t *extra, size_t n_extra,
                         FILE *out);

/* Load a whole action log from f (already opened, not closed by the
 * callee). Returns PIRR_ACTION_LOG_OK and fills log, or an error code
 * (log->err_line holds the offending line on PIRR_ACTION_LOG_E_LINE). */
pirr_action_log_err_t pirr_action_log_load(FILE *f, pirr_action_log_t *log);

/* Load a whole action log from the file at path: open, load, close.
 * Returns PIRR_ACTION_LOG_OK and fills log, PIRR_ACTION_LOG_E_OPEN if
 * the path cannot be opened, or any pirr_action_log_load error code. */
pirr_action_log_err_t pirr_action_log_load_path(const char *path,
                                                pirr_action_log_t *log);

#endif /* PIRR_ACTION_LOG_H */
