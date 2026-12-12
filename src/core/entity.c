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

/* Wound progression: per-hour per-mille roll rates (hit if the roll's
 * hash % 1000 < rate * dt / 3600). */
#define WOUND_INFECT_PM_H  100u   /* fresh -> infected: 10%/h */
#define WOUND_AGGRAV_PM_H  200u   /* infected worsens: 20%/h */
#define WOUND_HEAL_PM_H    500u   /* cleaned + resting heals: 50%/h */

/* Carried mass up to the limit adds this much fatigue drain on a move. */
#define LOAD_TIRED  0.5f

/* While resting, fatigue recovers at this rate (full in ~8 h of sleep). */
#define FATIGUE_RECOVER_S  (1.0f / (8.0f * 3600.0f))

#define ALT_LAPSE_C_PER_M  0.0065f   /* standard atmosphere */

/* Fertility at/above which grass/sand grows edible plants. */
#define BERRY_FERT_MIN 0.45f

/* Tile forage roll salts (rlk_hash_at): separate the yield and fell
 * rolls of the same tile. */
#define TILE_YIELD_SALT 55
#define TILE_FELL_SALT  56

static const pirr_item_t item_tpl[PIRR_ITEM_COUNT] = {
    [PIRR_ITEM_BERRY]  = { PIRR_ITEM_BERRY,  0.2f, 0.20f },
    [PIRR_ITEM_BRANCH] = { PIRR_ITEM_BRANCH, 1.5f, 0.0f  },
    [PIRR_ITEM_STONE]  = { PIRR_ITEM_STONE,  2.0f, 0.0f  },
};

int
pirr_entity_push(pirr_entity_list_t *l, int x, int y) {
    assert(l);
    if (l->n >= l->cap)
        return -1;
    pirr_entity_t *e = &l->ents[(size_t)l->n];
    *e = (pirr_entity_t){ .base = { .x = x, .y = y } };   /* rest zeroed */
    for (int i = 0; i < PIRR_NEED_COUNT; i++)
        e->needs.v[i] = 1.0f;
    return l->n++;
}

void
pirr_needs_update(pirr_needs_t *n, const pirr_wound_t *wound, uint64_t dt,
                  const pirr_needs_ctx_t *ctx) {
    assert(n && wound && ctx && ctx->tile && dt > 0);

    const pirr_tile_vals_t *tile = ctx->tile;
    float load01 = ctx->load01;
    if (load01 < 0.0f) load01 = 0.0f;
    if (load01 > 1.0f) load01 = 1.0f;
    const float dtf = (float)dt;
    const float rest = ctx->resting ? 0.5f : 1.0f;
    const int infected = wound->state == PIRR_WOUND_INFECTED;

    /* Thirst: worse in dry air and on the move; a wound bleeds. */
    float rate = THIRST_DRAIN_S * (1.0f + (1.0f - tile->humidity)) * rest;
    if (ctx->active)
        rate *= 1.5f;
    rate *= 1.0f + 0.5f * wound->severity + 0.25f * (float)infected;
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
        rate *= 1.0f + 0.25f * wound->severity + 0.25f * (float)infected;
        n->v[PIRR_NEED_FATIGUE] -= rate * dtf;
    }

    /* Warmth: relax toward the equilibrium (felt temperature, cover
     * plus the bed bonus, metabolic heat when moving); no lower clamp
     * on it -- on a cold night it is negative and warmth sinks to 0. */
    float cov = tile->cover + ctx->cover_bonus;
    if (cov > 1.0f) cov = 1.0f;
    float eq = (tile->temperature - ALT_LAPSE_C_PER_M * tile->altitude)
             / WARM_SPAN_C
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
pirr_wound_update(pirr_wound_t *w, uint64_t seed, uint64_t turn, int id,
                  uint64_t dt, int resting) {
    assert(w);
    if (w->state == PIRR_WOUND_NONE)
        return PIRR_DEATH_NONE;
    const uint64_t base = rlk_hash_sub(rlk_hash_sub(seed, turn),
                                       (uint64_t)(uint32_t)id);
    if (w->state == PIRR_WOUND_FRESH &&
        rlk_hash_sub(base, 1) % 1000u < WOUND_INFECT_PM_H * dt / 3600u)
        w->state = PIRR_WOUND_INFECTED;
    if (w->state == PIRR_WOUND_INFECTED &&
        rlk_hash_sub(base, 2) % 1000u < WOUND_AGGRAV_PM_H * dt / 3600u) {
        if (w->severity >= PIRR_WOUND_SEV_MAX)
            return PIRR_DEATH_WOUND;
        w->severity++;
    }
    if (w->state == PIRR_WOUND_CLEANED && resting &&
        rlk_hash_sub(base, 3) % 1000u < WOUND_HEAL_PM_H * dt / 3600u) {
        w->severity--;
        if (w->severity == 0)
            w->state = PIRR_WOUND_NONE;
    }
    return PIRR_DEATH_NONE;
}

void
pirr_wound_roll(uint64_t seed, uint64_t turn, int id, unsigned pm,
                pirr_wound_t *w) {
    assert(w);
    uint64_t h = rlk_hash_sub(rlk_hash_sub(seed, turn),
                              (uint64_t)(uint32_t)id);
    if (h % 1000u >= pm)
        return;
    if (w->state != PIRR_WOUND_INFECTED)
        w->state = PIRR_WOUND_FRESH;
    if (w->severity < PIRR_WOUND_SEV_MAX)
        w->severity++;
}

pirr_item_t
pirr_item_make(uint8_t kind) {
    assert(kind < PIRR_ITEM_COUNT);
    return item_tpl[kind];
}

float
pirr_entity_mass(const pirr_entity_t *e) {
    assert(e);
    float m = 0.0f;
    for (int i = 0; i < e->n_inv; i++)
        m += e->inv[i].mass_kg;
    return m;
}

int
pirr_entity_add(pirr_entity_t *e, const pirr_item_t *items, int n) {
    assert(e && items && n >= 0);
    float m = pirr_entity_mass(e);
    for (int i = 0; i < n; i++)
        m += items[i].mass_kg;
    if (e->n_inv + n > PIRR_INV_CAP || m > PIRR_CARRY_LIMIT_KG)
        return 0;
    for (int i = 0; i < n; i++)
        e->inv[e->n_inv + i] = items[i];
    e->n_inv = (uint8_t)(e->n_inv + n);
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
    const uint64_t roll = rlk_hash_at(w->seed, x, y, TILE_YIELD_SALT);
    int kind = -1, count = 0;
    if (t->kind == PIRR_TILE_ROCK) {
        kind = PIRR_ITEM_STONE;
        count = 1 + (int)(roll % 2u);
    } else if ((t->kind == PIRR_TILE_GRASS || t->kind == PIRR_TILE_SAND)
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
    if (!t || t->kind != PIRR_TILE_FOREST)
        return 0;
    const uint64_t roll = rlk_hash_at(w->seed, x, y, TILE_FELL_SALT);
    int count = 1 + (int)(roll % 2u);
    if (count > cap)
        count = cap;
    for (int i = 0; i < count; i++)
        out[i] = pirr_item_make(PIRR_ITEM_BRANCH);
    return count;
}
