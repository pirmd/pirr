#ifndef PIRR_ENTITY_H
#define PIRR_ENTITY_H

/* Entities: positioned actors that carry their own needs and wounds. The
 * player is entity 0, nothing special-cases it. Needs are continuous
 * reservoirs in [0,1] (1 = satisfied), drained by the action clock and
 * modulated by the tile under the entity and by the other needs. The
 * tiers P0..P3 are display-only: the sim stays continuous. */

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

#include "rlk.h"

#include "world.h"   /* pirr_tile_vals_t */

typedef enum {
    PIRR_NEED_THIRST = 0,
    PIRR_NEED_HUNGER,
    PIRR_NEED_WARMTH,
    PIRR_NEED_FATIGUE,
    PIRR_NEED_COUNT
} pirr_need_t;

typedef struct {
    float v[PIRR_NEED_COUNT];   /* 0..1, 1 = satisfied */
} pirr_needs_t;

typedef struct {
    rlk_entity_t base;          /* world position, in tiles */
    pirr_needs_t needs;
    uint8_t      wound;         /* severity 0..3, 0 = unwounded */
} pirr_entity_t;

typedef struct {
    pirr_entity_t *ents;
    int n, cap;
} pirr_entity_list_t;

/* Append an entity at (x, y) with full needs and no wound. Returns the
 * id of the new entity, or -1 if the list is full. */
int pirr_entity_push(pirr_entity_list_t *l, int x, int y);

/* Entity by id, NULL if out of range. */
static inline pirr_entity_t *
pirr_entity_get(pirr_entity_list_t *l, int id) {
    assert(l);
    if (id < 0 || id >= l->n)
        return NULL;
    return &l->ents[(size_t)id];
}

/* Move entity id by (dx, dy). All-or-nothing: 1 if moved, 0 if the target
 * tile is outside the tilemap (blocked, position kept). */
static inline int
pirr_entity_move(const rlk_tilemap_t *tm, pirr_entity_list_t *l, int id,
                 int dx, int dy) {
    assert(tm && l);
    pirr_entity_t *e = pirr_entity_get(l, id);
    assert(e);
    if (!rlk_tilemap_get(tm, e->base.x + dx, e->base.y + dy))
        return 0;
    e->base.x += dx;
    e->base.y += dy;
    return 1;
}

/* Display tier of a reservoir value: P0 >= 0.70, P1 >= 0.40, P2 >= 0.15,
 * P3 below. */
int pirr_need_tier(float v);

/* Advance the needs of one entity by dt seconds of action clock. v is the
 * tile values under the entity (NULL = neutral: 15 deg C, humidity 0.5,
 * no cover); active = the entity moved during this action. Thirst,
 * hunger and fatigue only drain; warmth relaxes toward an equilibrium
 * set by the tile temperature, cover and activity. Cascades: a cold,
 * hungry or thirsty entity tires faster; a wound bleeds (thirst drains
 * faster) and tires. Clamped to [0,1]. Deterministic. */
void pirr_needs_update(pirr_needs_t *n, uint8_t wound, uint64_t dt,
                       const pirr_tile_vals_t *v, int active);

/* 1 if moving under these needs on this tile risks a wound: fatigue
 * tier >= 2 on wet (humidity >= 0.7) or rough ground. */
int pirr_move_risky(const pirr_needs_t *n, const pirr_tile_vals_t *v,
                    int rough);

/* Deterministic wound roll after a risky move: a hit (3%, from a hash of
 * seed, turn and id -- no PRNG state) raises the severity by 1, capped at
 * 3. Returns the new severity. */
uint8_t pirr_wound_roll(uint64_t seed, uint64_t turn, int id, uint8_t wound);

#endif /* PIRR_ENTITY_H */
