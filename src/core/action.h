#ifndef PIRR_ACTION_H
#define PIRR_ACTION_H

/* Action log (journal) format, version 7.
 *
 * A journal is a text file: the magic "pirr-journal v7" on the first
 * line, then one action per line. Blank lines and '#' comment lines are
 * ignored; a "# seed N" comment line conventionally carries the replay
 * seed. Actions:
 *   move N | move E | move S | move W    one tile, costs PIRR_COST_MOVE_S s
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
 * v4: the action clock is in seconds (was: 1 action = 1 turn); the journal
 * lines are textually unchanged.
 * v5: new `drink`, `take`, `cut`, `eat <index>` actions; pirr_action_t
 * gains an arg field (the eat index).
 * v6: new `rest` and `sleep` actions; sleep is cut short at a P3 need, so
 * its effective clock cost can be below PIRR_COST_SLEEP_S.
 * v7: new `clean` action (clean a dirty wound next to water).
 * Any new action or changed semantics bumps the version.
 */

#include <stdint.h>

#define PIRR_JOURNAL_MAGIC "pirr-journal v7"

/* Action costs in seconds: the sim clock advances by the cost of each
 * applied action, so the sum of the costs equals the clock advance. The
 * cost is a pure function of the kind: a blocked action (drink without
 * water, clean without a wound) still costs its time. */
#define PIRR_COST_MOVE_S  2u
#define PIRR_COST_WAIT_S  10u
#define PIRR_COST_PLACE_S 10u
#define PIRR_COST_DRINK_S 60u
#define PIRR_COST_TAKE_S  10u
#define PIRR_COST_CUT_S   240u
#define PIRR_COST_EAT_S   300u
#define PIRR_COST_REST_S  600u     /* 10 min */
#define PIRR_COST_SLEEP_S 28800u   /* 8 h, cut short at a P3 need */
#define PIRR_COST_CLEAN_S 60u

typedef enum {
    PIRR_ACT_NONE,   /* zero value: a zero-init pirr_action_t is NONE;
                        never in journals, pirr_sim_apply ignores it */
    PIRR_ACT_MOVE,
    PIRR_ACT_WAIT,
    PIRR_ACT_PLACE,
    PIRR_ACT_DRINK,
    PIRR_ACT_TAKE,
    PIRR_ACT_CUT,
    PIRR_ACT_EAT,
    PIRR_ACT_REST,
    PIRR_ACT_SLEEP,
    PIRR_ACT_CLEAN,
} pirr_act_kind_t;

typedef struct {
    uint8_t kind;   /* pirr_act_kind_t */
    uint8_t arg;    /* PIRR_ACT_EAT only: inventory index */
    int8_t  dx;     /* PIRR_ACT_MOVE only */
    int8_t  dy;
} pirr_action_t;

#define PIRR_ACTION_WAIT  ((pirr_action_t){ .kind = PIRR_ACT_WAIT })
#define PIRR_ACTION_NONE  ((pirr_action_t){ .kind = PIRR_ACT_NONE })
#define PIRR_ACTION_PLACE ((pirr_action_t){ .kind = PIRR_ACT_PLACE })
#define PIRR_ACTION_DRINK ((pirr_action_t){ .kind = PIRR_ACT_DRINK })
#define PIRR_ACTION_TAKE  ((pirr_action_t){ .kind = PIRR_ACT_TAKE })
#define PIRR_ACTION_CUT   ((pirr_action_t){ .kind = PIRR_ACT_CUT })
#define PIRR_ACTION_REST  ((pirr_action_t){ .kind = PIRR_ACT_REST })
#define PIRR_ACTION_SLEEP ((pirr_action_t){ .kind = PIRR_ACT_SLEEP })
#define PIRR_ACTION_CLEAN ((pirr_action_t){ .kind = PIRR_ACT_CLEAN })

/* Cost in seconds of one action of this kind; 0 for PIRR_ACT_NONE. */
uint64_t pirr_action_cost(uint8_t kind);

/* Check a journal header line: 1 if it carries the journal magic, else 0. */
int pirr_action_check_header(const char *line);

/* Parse one journal line into out.
 * Returns 1 on action, 0 on blank/comment line, -1 on malformed line. */
int pirr_action_parse(const char *line, pirr_action_t *out);

#endif /* PIRR_ACTION_H */
