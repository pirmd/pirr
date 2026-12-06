#ifndef PIRR_ACTION_LOG_H
#define PIRR_ACTION_LOG_H

/* Action log format, version 9.
 *
 * An action log is a text file: the magic "pirr-action-log v9" on the
 * first line, then one action per line. Line endings are LF only (a CRLF
 * header is rejected). Blank lines and '#' comment lines
 * are ignored; a "# seed N" comment line conventionally carries the replay
 * seed. Actions:
 *   move N | move E | move S | move W    one tile, costs PIRR_COST_MOVE_S s
 *   move NE | move NW | move SE | move SW
 *                                        diagonal tile, costs
 *                                        PIRR_COST_MOVE_DIAG_S s
 *   wait                                 costs PIRR_COST_WAIT_S s, no movement
 *   place                                pose a marker on the current tile,
 *                                        costs PIRR_COST_PLACE_S s
 *   drink                                drink from an adjacent water tile,
 *                                        costs PIRR_COST_DRINK_S s
 *   take                                 pick up everything pickable on the
 *                                        current tile, costs PIRR_COST_TAKE_S s
 *   cut                                  fell the forest tile under the
 *                                        player (forest -> grass),
 *                                        costs PIRR_COST_CUT_S s
 *   eat <index>                          eat inventory item <index>,
 *                                        costs PIRR_COST_EAT_S s
 *   rest                                 rest 10 min, costs PIRR_COST_REST_S s
 *   sleep                                sleep up to 8 h, costs at most
 *                                        PIRR_COST_SLEEP_S s; cut short when
 *                                        a need reaches tier P3
 *   clean                                clean a dirty wound at an adjacent
 *                                        water tile, costs PIRR_COST_CLEAN_S s
 *
 * v2: infinite chunked world, spawn on flat land near water, water blocks
 * movement (grammar unchanged from v1).
 * v3: new `place` action (a marker trace on the player's tile).
 * v4: the action clock is in seconds (was: 1 action = 1 turn); the log
 * lines are textually unchanged.
 * v5: new `drink`, `take`, `cut`, `eat <index>` actions; pirr_action_t
 * gains an arg field (the eat index).
 * v6: new `rest` and `sleep` actions; sleep is cut short at a P3 need, so
 * its effective clock cost can be below PIRR_COST_SLEEP_S.
 * v7: new `clean` action (clean a dirty wound next to water).
 * v8: diagonal moves `move NE/NW/SE/SW`, cost PIRR_COST_MOVE_DIAG_S (3 s)
 *     instead of PIRR_COST_MOVE_S (2 s) for axis-aligned moves.
 * v9: the file is renamed action log, the header magic becomes
 *     "pirr-action-log v9"; the action lines are textually unchanged.
 * Any new action or changed semantics bumps the version.
 *
 * Malformed input is rejected with PIRR_ALOG_E_LINE: an embedded NUL byte,
 * an overlong line, or a "# seed" value that overflows uint64 (leading
 * blanks before "# seed" are accepted). Valid v9 logs parse unchanged, so
 * this tightening does not bump the version.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "action.h"

#define PIRR_ACTION_LOG_MAGIC "pirr-action-log v9"

/* Maximum number of actions a caller buffer holds: the cap the binaries
 * pass in pirr_action_log_t.cap. */
#define PIRR_ACTION_LOG_CAP_MAX (1u << 20)

/* Load result codes. */
typedef enum {
    PIRR_ALOG_OK = 0,
    PIRR_ALOG_E_HEADER,   /* missing or invalid magic header */
    PIRR_ALOG_E_LINE,     /* malformed action line (see err_line) */
    PIRR_ALOG_E_CAP,      /* more actions than cap */
    PIRR_ALOG_E_OPEN,     /* path could not be opened */
} pirr_alog_err_t;

/* Whole-log loader state. Caller sets actions + cap before the call; the
 * rest is filled by pirr_action_log_load. */
typedef struct {
    pirr_action_t *actions;   /* caller-provided buffer */
    size_t cap;               /* capacity of actions, in entries */
    size_t n;                 /* out: number of actions read */
    int    have_seed;         /* out: a "# seed N" comment was read */
    uint64_t seed;            /* out: that seed */
    char   err_line[256];     /* out: offending line on PIRR_ALOG_E_LINE */
} pirr_action_log_t;

/* Check a log header line: 1 if it is exactly the magic line (trailing LF
 * or EOF), else 0. */
int pirr_action_log_check_header(const char *line);

/* Parse one log line into out.
 * Returns 1 on action, 0 on blank/comment line, -1 on malformed line. */
int pirr_action_log_parse(const char *line, pirr_action_t *out);

/* Format one action as a log line (no trailing newline) into buf.
 * Returns the number of characters written (excluding the NUL), or -1 if
 * buf is too small. Round-trip: parse(format(a)) == a for valid actions. */
int pirr_action_log_format(const pirr_action_t *a, char *buf, size_t cap);

/* Pure-log analytics (pass over the log, no sim run): histogram per kind,
 * move directions, nominal time budget (sum of pirr_action_cost). */
typedef struct {
    long n;                           /* action count */
    long by_kind[PIRR_ACT_CLEAN + 1]; /* histogram per kind */
    long moves[9];                    /* (dy+1)*3+(dx+1); cell 4 = no move */
    uint64_t nominal;                 /* sum of pirr_action_cost, seconds */
} pirr_action_log_stats_t;

void pirr_action_log_stats(const pirr_action_log_t *log,
                           pirr_action_log_stats_t *st);

/* Length of the longest common action prefix of two logs. */
long pirr_action_log_common_prefix(const pirr_action_log_t *a,
                                   const pirr_action_log_t *b);

/* Fork a log: write header + "# seed" (when present) + the first k actions
 * of src + n_extra extra actions to out, as an ordinary v9 log (readable
 * by any consumer). src is never mutated. Returns 0, -1 on bad k or
 * write error. */
int pirr_action_log_fork(const pirr_action_log_t *src, long k,
                         const pirr_action_t *extra, size_t n_extra,
                         FILE *out);

/* Load a whole action log from f (already opened, not closed by the callee).
 * Returns PIRR_ALOG_OK and fills log, or an error code (log->err_line holds
 * the offending line on PIRR_ALOG_E_LINE). */
pirr_alog_err_t pirr_action_log_load(FILE *f, pirr_action_log_t *log);

/* Open path ("r"; stdin when path is NULL), load the whole log, close the
 * stream unless it is stdin. Same returns as pirr_action_log_load plus
 * PIRR_ALOG_E_OPEN. log->actions storage stays caller-provided. */
pirr_alog_err_t pirr_action_log_load_path(const char *path,
                                          pirr_action_log_t *log);

#endif /* PIRR_ACTION_LOG_H */
