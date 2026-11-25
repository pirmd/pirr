#ifndef PIRR_ACTION_H
#define PIRR_ACTION_H

/* Action log (journal) format, version 4.
 *
 * A journal is a text file: first line is the magic "pirr-journal v4",
 * then one action per line. Blank lines and lines starting with '#' are
 * ignored. A "# seed N" comment line conventionally carries the replay
 * seed; headless uses it when --seed is omitted. Actions:
 *   move N | move E | move S | move W    one tile, costs PIRR_COST_MOVE_S s
 *   wait                                 costs PIRR_COST_WAIT_S s, no movement
 *   place                                pose a marker on the current tile,
 *                                        costs PIRR_COST_PLACE_S s
 *
 * v2: infinite chunked world, spawn on flat land near water, water blocks
 * movement (grammar unchanged from v1).
 * v3: new `place` action (a marker trace on the player's tile).
 * v4: the action clock is in seconds (was: 1 action = 1 turn); the journal
 * lines are textually unchanged.
 * Bumping the format (new action, changed semantics) requires a version
 * bump and regeneration of the golden replays in the same commit.
 */

#include <stdint.h>

#define PIRR_JOURNAL_MAGIC "pirr-journal v4"

/* Action costs in seconds: the sim clock advances by the cost of each
 * applied action, so the sum of the costs equals the clock advance. */
#define PIRR_COST_MOVE_S  2u
#define PIRR_COST_WAIT_S 10u
#define PIRR_COST_PLACE_S 10u

typedef enum {
    PIRR_ACT_NONE,   /* no game action: the zero value (first member), so a
                        zero-init pirr_action_t is NONE. Input events with no
                        game mapping; never in journals; pirr_sim_apply
                        ignores it (no clock advance) */
    PIRR_ACT_MOVE,
    PIRR_ACT_WAIT,
    PIRR_ACT_PLACE,
} pirr_act_kind_t;

typedef struct {
    uint8_t kind;   /* pirr_act_kind_t */
    int8_t  dx;     /* PIRR_ACT_MOVE only */
    int8_t  dy;
} pirr_action_t;

#define PIRR_ACTION_WAIT ((pirr_action_t){ .kind = PIRR_ACT_WAIT, .dx = 0, .dy = 0 })
#define PIRR_ACTION_NONE ((pirr_action_t){ .kind = PIRR_ACT_NONE, .dx = 0, .dy = 0 })
#define PIRR_ACTION_PLACE ((pirr_action_t){ .kind = PIRR_ACT_PLACE, .dx = 0, .dy = 0 })

/* Cost in seconds of one action of this kind; 0 for PIRR_ACT_NONE. */
uint64_t pirr_action_cost(uint8_t kind);

/* Check a journal header line: 1 if it carries the journal magic, else 0. */
int pirr_action_check_header(const char *line);

/* Parse one journal line into out.
 * Returns 1 on action, 0 on blank/comment line, -1 on malformed line. */
int pirr_action_parse(const char *line, pirr_action_t *out);

#endif /* PIRR_ACTION_H */
