#ifndef PIRR_ACTION_LOG_H
#define PIRR_ACTION_LOG_H

/* Text action log, format v9: magic line, then one action per line, LF
 * only (any CR byte is rejected). Blank lines and '#' comments are
 * ignored; one "# seed N" line (required) carries the replay seed.
 * Words and costs: action.h. New action or semantics: bump the version. */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "action.h"

#define PIRR_ACTION_LOG_MAGIC "pirr-action-log v9"

/* PIRR_ACTION_LOG_CAP_MAX is the standard log cap: every action buffer
 * in the binaries is sized by it. */
#define PIRR_ACTION_LOG_CAP_MAX (1u << 20)

/* pirr_action_log_err_t: load result codes. */
typedef enum {
    PIRR_ACTION_LOG_OK = 0,
    PIRR_ACTION_LOG_E_HEADER,   /* missing or invalid magic header */
    PIRR_ACTION_LOG_E_LINE,     /* malformed action line (see err_line) */
    PIRR_ACTION_LOG_E_CAP,      /* more actions than cap */
    PIRR_ACTION_LOG_E_OPEN,     /* path cannot be opened for reading */
    PIRR_ACTION_LOG_E_SEED,     /* no "# seed N" line */
} pirr_action_log_err_t;

/* pirr_action_log_t is the whole-log loader state. Caller sets actions +
 * cap before the call; the rest is filled by pirr_action_log_load. */
typedef struct {
    pirr_action_t *actions;   /* caller-provided buffer */
    size_t n;                 /* out: number of actions read */
    size_t cap;               /* capacity of actions, in entries */
    uint64_t seed;            /* out: the "# seed N" value */
    char   err_line[256];     /* out: offending line */
} pirr_action_log_t;

/* pirr_action_log_parse parses one log line into out.
 * Returns 1 on action, 0 on blank/comment line, -1 on malformed line. */
int pirr_action_log_parse(const char *line, pirr_action_t *out);

/* pirr_action_log_format formats one action as a log line (no trailing
 * newline) into buf. Returns the number of characters written (excluding
 * the NUL), or -1 if buf is too small. Round-trip: parse(format(a)) == a
 * for valid actions. */
int pirr_action_log_format(const pirr_action_t *a, char *buf, size_t cap);

/* pirr_action_log_load loads a whole action log from f (already opened,
 * not closed by the callee). Returns PIRR_ACTION_LOG_OK and fills log,
 * or an error code (log->err_line holds the offending line on
 * PIRR_ACTION_LOG_E_LINE). */
pirr_action_log_err_t pirr_action_log_load(FILE *f, pirr_action_log_t *log);

/* pirr_action_log_load_path loads a whole action log from the file at
 * path: open, load, close. Returns PIRR_ACTION_LOG_OK and fills log,
 * PIRR_ACTION_LOG_E_OPEN if the path cannot be opened, or any
 * pirr_action_log_load error code. */
pirr_action_log_err_t pirr_action_log_load_path(const char *path,
                                                pirr_action_log_t *log);

#endif /* PIRR_ACTION_LOG_H */
