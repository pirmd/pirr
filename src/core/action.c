#include <assert.h>

#include "action.h"

uint64_t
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
