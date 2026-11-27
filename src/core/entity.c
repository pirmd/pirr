#include <assert.h>

#include "entity.h"

/* Reference drain rates, in reservoir units per second of action clock,
 * tuned on the compressed clock: thirst empties in ~2.5 days, hunger in
 * ~10 days, an idle entity tires in ~2 days, a walking one in ~8 h. */
#define THIRST_DRAIN_S  (1.0f / (2.5f * 86400.0f))
#define HUNGER_DRAIN_S  (1.0f / (10.0f * 86400.0f))
#define FATIGUE_IDLE_S  (1.0f / (2.0f * 86400.0f))
#define FATIGUE_MOVE_S  (1.0f / (8.0f * 3600.0f))

/* Warmth relaxes toward its equilibrium with this time constant: fast
 * enough to feel the microclimate, slow enough to matter over a night. */
#define WARMTH_TAU_S  3600.0f
#define WARM_SPAN_C   20.0f   /* equilibrium spans 0..1 over [0, 20] deg C */

#define WET_HUMIDITY  0.7f    /* humidity at/above: slippery ground */
#define WOUND_HIT_PM  30      /* hit if roll % 1000 < 30 (3%) */

int
pirr_entity_push(pirr_entity_list_t *l, int x, int y) {
    assert(l);
    if (l->n >= l->cap)
        return -1;
    pirr_entity_t *e = &l->ents[(size_t)l->n];
    *e = (pirr_entity_t){ .base = { .x = x, .y = y }, .wound = 0 };
    for (int i = 0; i < PIRR_NEED_COUNT; i++)
        e->needs.v[i] = 1.0f;
    return l->n++;
}

int
pirr_need_tier(float v) {
    if (v >= 0.70f) return 0;
    if (v >= 0.40f) return 1;
    if (v >= 0.15f) return 2;
    return 3;
}

void
pirr_needs_update(pirr_needs_t *n, uint8_t wound, uint64_t dt,
                  const pirr_tile_vals_t *v, int active) {
    assert(n && dt > 0);

    float temp = 15.0f, hum = 0.5f, cover = 0.0f;
    if (v) {
        temp = v->temperature;
        hum = v->humidity;
        cover = v->cover;
    }
    const float dtf = (float)dt;

    /* Thirst: worse in dry air and on the move; a wound bleeds. */
    float rate = THIRST_DRAIN_S * (1.0f + (1.0f - hum));
    if (active)
        rate *= 1.5f;
    rate *= 1.0f + 0.5f * wound;
    n->v[PIRR_NEED_THIRST] -= rate * dtf;

    /* Hunger: base drain, slightly worse on the move. */
    n->v[PIRR_NEED_HUNGER] -= HUNGER_DRAIN_S * (active ? 1.2f : 1.0f) * dtf;

    /* Fatigue: drains with effort, accelerated by cold, hunger, thirst
     * and wounds. */
    rate = active ? FATIGUE_MOVE_S : FATIGUE_IDLE_S;
    if (pirr_need_tier(n->v[PIRR_NEED_WARMTH]) >= 2 ||
        pirr_need_tier(n->v[PIRR_NEED_HUNGER]) >= 2 ||
        pirr_need_tier(n->v[PIRR_NEED_THIRST]) >= 2)
        rate *= 1.5f;
    rate *= 1.0f + 0.25f * wound;
    n->v[PIRR_NEED_FATIGUE] -= rate * dtf;

    /* Warmth: relaxes toward an equilibrium set by the air temperature,
     * sheltered by cover, raised by metabolic heat when moving. */
    float eq = temp / WARM_SPAN_C + cover * 0.15f + (active ? 0.25f : 0.0f);
    if (eq < 0.0f) eq = 0.0f;
    if (eq > 1.0f) eq = 1.0f;
    n->v[PIRR_NEED_WARMTH] +=
        (eq - n->v[PIRR_NEED_WARMTH]) * (dtf / WARMTH_TAU_S);

    for (int i = 0; i < PIRR_NEED_COUNT; i++) {
        if (n->v[i] < 0.0f) n->v[i] = 0.0f;
        if (n->v[i] > 1.0f) n->v[i] = 1.0f;
    }
}

int
pirr_move_risky(const pirr_needs_t *n, const pirr_tile_vals_t *v, int rough) {
    assert(n);
    if (pirr_need_tier(n->v[PIRR_NEED_FATIGUE]) < 2)
        return 0;
    if (rough)
        return 1;
    return v && v->humidity >= WET_HUMIDITY;
}

uint8_t
pirr_wound_roll(uint64_t seed, uint64_t turn, int id, uint8_t wound) {
    uint64_t h = rlk_hash_sub(rlk_hash_sub(seed, turn),
                              (uint64_t)(uint32_t)id);
    if (h % 1000u >= WOUND_HIT_PM)
        return wound;
    return wound < 3 ? (uint8_t)(wound + 1) : wound;
}
