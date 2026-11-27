#ifndef PIRR_ACTION_H
#define PIRR_ACTION_H

/* Actions: kinds, costs, the action type. The text action log format
 * (magic, line grammar, loader) lives in action_log.h. */

#include <stdint.h>

/* Action costs in seconds: the sim clock advances by the cost of each
 * applied action, so the sum of the costs equals the clock advance. The
 * cost is a pure function of the action: a blocked action (drink without
 * water, clean without a wound) still costs its time. */
#define PIRR_COST_MOVE_S  2u
#define PIRR_COST_MOVE_DIAG_S 3u   /* diagonal move: longer than axis-aligned */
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
                        never in action logs, pirr_sim_apply ignores it */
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
uint64_t pirr_action_cost(const pirr_action_t *a);

#endif /* PIRR_ACTION_H */
