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

/* Carried mass up to the limit adds this much fatigue drain on a move. */
#define LOAD_TIRED  0.5f

/* While resting, fatigue recovers at this rate (full in ~8 h of sleep). */
#define FATIGUE_RECOVER_S  (1.0f / (8.0f * 3600.0f))

/* Altitude lapse rate: felt temperature drops this much per meter. */
#define ALT_LAPSE_C_PER_M  0.0065f

/* Fertility at/above which grass/sand grows edible plants. */
#define BERRY_FERT_MIN 0.45f

/* Item templates: mass in kg, nutrition = hunger restored when eaten. */
static const pirr_item_t item_tpl[PIRR_ITEM_COUNT] = {
    [PIRR_ITEM_BERRY]  = { PIRR_ITEM_BERRY,  0.2f, 0.20f },
    [PIRR_ITEM_BRANCH] = { PIRR_ITEM_BRANCH, 1.5f, 0.0f  },
    [PIRR_ITEM_STONE]  = { PIRR_ITEM_STONE,  2.0f, 0.0f  },
};

static const char *const item_label[PIRR_ITEM_COUNT] =
    { "berries", "branch", "stone" };

int
pirr_entity_push(pirr_entity_list_t *l, int x, int y) {
    assert(l);
    if (l->n >= l->cap)
        return -1;
    pirr_entity_t *e = &l->ents[(size_t)l->n];
    *e = (pirr_entity_t){ .base = { .x = x, .y = y }, .wound = 0, .dead = 0,
                          .inv_n = 0 };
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
                  const pirr_needs_ctx_t *ctx) {
    assert(n && ctx && dt > 0);

    float temp = 15.0f, hum = 0.5f, cover = 0.0f, alt = 0.0f;
    if (ctx->tile) {
        temp = ctx->tile->temperature;
        hum = ctx->tile->humidity;
        cover = ctx->tile->cover;
        alt = ctx->tile->altitude;
    }
    float load01 = ctx->load01;
    if (load01 < 0.0f) load01 = 0.0f;
    if (load01 > 1.0f) load01 = 1.0f;
    const float dtf = (float)dt;
    const float rest = ctx->resting ? 0.5f : 1.0f;

    /* Thirst: worse in dry air and on the move; a wound bleeds. */
    float rate = THIRST_DRAIN_S * (1.0f + (1.0f - hum)) * rest;
    if (ctx->active)
        rate *= 1.5f;
    rate *= 1.0f + 0.5f * wound;
    n->v[PIRR_NEED_THIRST] -= rate * dtf;

    /* Hunger: base drain, slightly worse on the move. */
    n->v[PIRR_NEED_HUNGER] -=
        HUNGER_DRAIN_S * (ctx->active ? 1.2f : 1.0f) * rest * dtf;

    /* Fatigue: drains with effort, recovers while resting; accelerated by
     * cold, hunger, thirst, wounds and (on a move) a heavy pack. */
    if (ctx->resting) {
        n->v[PIRR_NEED_FATIGUE] += FATIGUE_RECOVER_S * dtf;
    } else {
        rate = ctx->active ? FATIGUE_MOVE_S * (1.0f + LOAD_TIRED * load01)
                           : FATIGUE_IDLE_S;
        if (pirr_need_tier(n->v[PIRR_NEED_WARMTH]) >= 2 ||
            pirr_need_tier(n->v[PIRR_NEED_HUNGER]) >= 2 ||
            pirr_need_tier(n->v[PIRR_NEED_THIRST]) >= 2)
            rate *= 1.5f;
        rate *= 1.0f + 0.25f * wound;
        n->v[PIRR_NEED_FATIGUE] -= rate * dtf;
    }

    /* Warmth: relaxes toward an equilibrium set by the felt temperature
     * (air minus the altitude lapse), sheltered by cover plus the bed
     * bonus, raised by metabolic heat when moving. No lower clamp on the
     * equilibrium: on a cold night it is negative and warmth relaxes below
     * zero (stored clamped to 0) -- that is how the cold kills. */
    float cov = cover + ctx->cover_bonus;
    if (cov > 1.0f) cov = 1.0f;
    float eq = (temp - ALT_LAPSE_C_PER_M * alt) / WARM_SPAN_C
             + cov * 0.15f + (ctx->active ? 0.25f : 0.0f);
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

pirr_item_t
pirr_item_make(uint8_t kind) {
    assert(kind < PIRR_ITEM_COUNT);
    return item_tpl[kind];
}

const char *
pirr_item_name(uint8_t kind) {
    assert(kind < PIRR_ITEM_COUNT);
    return item_label[kind];
}

float
pirr_entity_mass(const pirr_entity_t *e) {
    assert(e);
    float m = 0.0f;
    for (int i = 0; i < e->inv_n; i++)
        m += e->inv[i].mass_kg;
    return m;
}

int
pirr_entity_add(pirr_entity_t *e, const pirr_item_t *items, int n) {
    assert(e && items && n >= 0);
    float m = pirr_entity_mass(e);
    for (int i = 0; i < n; i++)
        m += items[i].mass_kg;
    if (e->inv_n + n > PIRR_INV_CAP || m > PIRR_CARRY_LIMIT_KG)
        return 0;
    for (int i = 0; i < n; i++)
        e->inv[e->inv_n + i] = items[i];
    e->inv_n = (uint8_t)(e->inv_n + n);
    return n;
}

/* One deterministic roll per tile decides what grows / lies there. */
int
pirr_tile_yield(const pirr_world_t *w, int x, int y,
                pirr_item_t *out, int cap) {
    assert(w && out && cap > 0);
    const rlk_tile_t *t = rlk_tilemap_get(&w->tm, x, y);
    if (!t || (t->flags & PIRR_TILE_FLAG_HARVESTED))
        return 0;
    const pirr_tile_vals_t *v = pirr_world_vals(w, x, y);
    const uint64_t roll = rlk_hash_at(w->seed, x, y, 55);
    int kind = -1, count = 0;
    if (t->type == PIRR_TILE_ROCK) {
        kind = PIRR_ITEM_STONE;
        count = 1 + (int)(roll % 2u);
    } else if ((t->type == PIRR_TILE_GRASS || t->type == PIRR_TILE_SAND)
               && v && v->fertility >= BERRY_FERT_MIN) {
        kind = PIRR_ITEM_BERRY;
        count = 1 + (int)(roll % 3u);
    }
    if (kind < 0)
        return 0;
    if (count > cap)
        count = cap;
    for (int i = 0; i < count; i++)
        out[i] = pirr_item_make((uint8_t)kind);
    return count;
}

int
pirr_tile_fell(const pirr_world_t *w, int x, int y,
               pirr_item_t *out, int cap) {
    assert(w && out && cap > 0);
    const rlk_tile_t *t = rlk_tilemap_get(&w->tm, x, y);
    if (!t || t->type != PIRR_TILE_FOREST)
        return 0;
    const uint64_t roll = rlk_hash_at(w->seed, x, y, 56);
    int count = 1 + (int)(roll % 2u);
    if (count > cap)
        count = cap;
    for (int i = 0; i < count; i++)
        out[i] = pirr_item_make(PIRR_ITEM_BRANCH);
    return count;
}

int
pirr_tile_water_adjacent(const pirr_world_t *w, int x, int y) {
    assert(w);
    static const int nb[4][2] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1} };
    for (int i = 0; i < 4; i++) {
        const rlk_tile_t *t = rlk_tilemap_get(&w->tm, x + nb[i][0],
                                              y + nb[i][1]);
        if (t && t->type == PIRR_TILE_WATER)
            return 1;
    }
    return 0;
}
