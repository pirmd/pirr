#ifndef PIRR_ACTION_H
#define PIRR_ACTION_H

/* Actions: kinds and costs. The text action log format (magic, line
 * grammar, loader) lives in action_log.h. */

#include <assert.h>
#include <stdint.h>

/* Action costs in seconds. A blocked action (drink without water,
 * clean without a wound) still costs its time. */
#define PIRR_COST_MOVE_S  2u
#define PIRR_COST_MOVE_DIAG_S 3u
#define PIRR_COST_WAIT_S  10u
#define PIRR_COST_PLACE_S 10u
#define PIRR_COST_DRINK_S 60u
#define PIRR_COST_TAKE_S  10u
#define PIRR_COST_CUT_S   240u
#define PIRR_COST_EAT_S   300u
#define PIRR_COST_REST_S  600u
#define PIRR_COST_SLEEP_S 28800u   /* 8 h */
#define PIRR_COST_CLEAN_S 60u

typedef enum {
    PIRR_ACT_NONE,   /* zero value: a zero-init pirr_action_t is NONE;
                        never in action logs, pirr_sim_step ignores it */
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
    PIRR_ACT_COUNT
} pirr_act_kind_t;

/* pirr_act_kind_name returns the canonical word of an action kind:
 * the log lines parse these back. "unknown" outside the enum. */
static inline const char *
pirr_act_kind_name(pirr_act_kind_t kind) {
    switch (kind) {
    case PIRR_ACT_NONE:  return "none";
    case PIRR_ACT_MOVE:  return "move";
    case PIRR_ACT_WAIT:  return "wait";
    case PIRR_ACT_PLACE: return "place";
    case PIRR_ACT_DRINK: return "drink";
    case PIRR_ACT_TAKE:  return "take";
    case PIRR_ACT_CUT:   return "cut";
    case PIRR_ACT_EAT:   return "eat";
    case PIRR_ACT_REST:  return "rest";
    case PIRR_ACT_SLEEP: return "sleep";
    case PIRR_ACT_CLEAN: return "clean";
    default:             return "unknown";
    }
}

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

/* pirr_action_cost returns the cost of an action in seconds; a diagonal
 * PIRR_ACT_MOVE costs PIRR_COST_MOVE_DIAG_S. PIRR_ACT_NONE costs 0. */
static inline uint64_t
pirr_action_cost(const pirr_action_t *a) {
    assert(a);
    if (a->kind == PIRR_ACT_MOVE && a->dx != 0 && a->dy != 0)
        return PIRR_COST_MOVE_DIAG_S;
    switch (a->kind) {
    case PIRR_ACT_MOVE:  return PIRR_COST_MOVE_S;
    case PIRR_ACT_WAIT:  return PIRR_COST_WAIT_S;
    case PIRR_ACT_PLACE: return PIRR_COST_PLACE_S;
    case PIRR_ACT_DRINK: return PIRR_COST_DRINK_S;
    case PIRR_ACT_TAKE:  return PIRR_COST_TAKE_S;
    case PIRR_ACT_CUT:   return PIRR_COST_CUT_S;
    case PIRR_ACT_EAT:   return PIRR_COST_EAT_S;
    case PIRR_ACT_REST:  return PIRR_COST_REST_S;
    case PIRR_ACT_SLEEP: return PIRR_COST_SLEEP_S;
    case PIRR_ACT_CLEAN: return PIRR_COST_CLEAN_S;
    default:             return 0;   /* PIRR_ACT_NONE: no clock advance */
    }
}

#endif /* PIRR_ACTION_H */
