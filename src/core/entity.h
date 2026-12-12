#ifndef PIRR_ENTITY_H
#define PIRR_ENTITY_H

/* Entities: positioned actors that carry their own needs, wounds and
 * inventory. The player is entity 0, nothing special-cases it. Needs are
 * continuous reservoirs in [0,1] (1 = satisfied), drained by the action
 * clock and modulated by the tile under the entity and by the other
 * needs. The tiers P0..P3 are display-only: the sim stays continuous.
 * The inventory is a fixed-cap list of items bounded by a total mass
 * limit; carried mass tires the mover. */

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

/* A wound is a state: severity (0..3, 0 = unwounded), dirty until cleaned
 * at water, infected once the dirt festers. */
typedef struct {
    uint8_t severity;   /* 0..3 */
    uint8_t dirty;      /* 1 = not cleaned since the hit */
    uint8_t infected;   /* 1 = infection running */
} pirr_wound_t;

typedef enum {
    PIRR_DEATH_NONE = 0,   /* alive */
    PIRR_DEATH_COLD,
    PIRR_DEATH_THIRST,
    PIRR_DEATH_HUNGER,
    PIRR_DEATH_EXHAUSTION,
    PIRR_DEATH_WOUND,
    PIRR_DEATH_COUNT
} pirr_death_cause_t;

typedef enum {
    PIRR_ITEM_BERRY = 0,   /* edible, grows on fertile grass/sand */
    PIRR_ITEM_BRANCH,      /* cut from a forest tile */
    PIRR_ITEM_STONE,       /* picked on rock */
    PIRR_ITEM_COUNT
} pirr_item_kind_t;

typedef struct {
    uint8_t kind;      /* pirr_item_kind_t */
    float   mass_kg;
    float   nutrition; /* hunger restored when eaten, 0 = not edible */
} pirr_item_t;

#define PIRR_INV_CAP         32
#define PIRR_CARRY_LIMIT_KG  15.0f

typedef struct {
    rlk_entity_t base;          /* world position, in tiles */
    pirr_needs_t needs;
    pirr_wound_t wound;
    uint8_t      dead;          /* 1 once a need or the wound killed it */
    uint8_t      dead_cause;    /* pirr_death_cause_t, NONE while alive */
    uint8_t      inv_n;
    pirr_item_t  inv[PIRR_INV_CAP];
} pirr_entity_t;

typedef struct {
    pirr_entity_t *ents;
    int n, cap;
} pirr_entity_list_t;

/* Append an entity at (x, y) with full needs, no wound, empty pack.
 * Returns the id of the new entity, or -1 if the list is full. */
int pirr_entity_push(pirr_entity_list_t *l, int x, int y);

/* Entity by id, NULL if out of range. */
static inline pirr_entity_t *
pirr_entity_get(pirr_entity_list_t *l, int id) {
    assert(l);
    if (id < 0 || id >= l->n)
        return NULL;
    return &l->ents[(size_t)id];
}

/* Display tier of a reservoir value: P0 >= 0.70, P1 >= 0.40, P2 >= 0.15,
 * P3 below. */
int pirr_need_tier(float v);

/* Context of one needs update: the tile under the entity, what the entity
 * did during the action, and the carried load. */
typedef struct {
    const pirr_tile_vals_t *tile;  /* NULL = neutral: 15 deg C, hum 0.5,
                                      alt 0, no cover */
    int      active;       /* moved this action: metabolic heat, effort */
    int      resting;      /* resting: fatigue recovers, drains halve */
    float    load01;       /* carried mass over PIRR_CARRY_LIMIT_KG */
    float    cover_bonus;  /* branch-bed insulation (a `sleep` with branches) */
} pirr_needs_ctx_t;

/* Advance the needs of one entity by dt seconds of action clock.
 * Thirst and hunger only drain (halved while resting); fatigue drains with
 * effort and recovers while resting; warmth relaxes toward an equilibrium
 * set by the felt temperature (air minus the altitude lapse), sheltered by
 * cover plus cover_bonus, raised by metabolic heat when active. The
 * equilibrium may be negative on a cold night: warmth then relaxes below
 * zero, is clamped to 0, and the sim flags the entity dead. Cascades: a
 * cold, hungry or thirsty entity tires faster; a wound bleeds (thirst drains
 * faster) and tires, worse when infected. Clamped to [0,1]. Deterministic. */
void pirr_needs_update(pirr_needs_t *n, const pirr_wound_t *wound,
                       uint64_t dt, const pirr_needs_ctx_t *ctx);

/* Advance a wound by dt seconds. A dirty wound can turn infected, an
 * infected one worsens (a severity-3 infected wound that worsens again is
 * mortal: returns PIRR_DEATH_WOUND), a clean uninfected wound on a resting
 * entity heals (severity -1). Rolls are per-hour per-mille rates hashed
 * from (seed, turn, id, stage) -- no PRNG state, deterministic.
 * Returns PIRR_DEATH_WOUND or PIRR_DEATH_NONE. */
uint8_t pirr_wound_update(pirr_wound_t *w, uint64_t seed, uint64_t turn,
                          int id, uint64_t dt, int resting);

/* 1 if moving under these needs on this tile risks a wound: fatigue
 * tier >= 2 on wet (humidity >= 0.7) or rough ground. */
int pirr_move_risky(const pirr_needs_t *n, const pirr_tile_vals_t *v,
                    int rough);

/* Deterministic wound acquisition roll (per-mille chance pm): a hit, from
 * a hash of seed, turn and id -- no PRNG state, raises the severity by 1
 * (capped at 3) and dirties the wound. */
void pirr_wound_roll(uint64_t seed, uint64_t turn, int id, unsigned pm,
                     pirr_wound_t *w);

/* Display name of a death cause ("none", "cold", ...); "unknown" for a
 * byte outside the enum. */
static inline const char *
pirr_death_cause_name(uint8_t cause) {
    switch (cause) {
    case PIRR_DEATH_NONE:       return "none";
    case PIRR_DEATH_COLD:       return "cold";
    case PIRR_DEATH_THIRST:     return "thirst";
    case PIRR_DEATH_HUNGER:     return "hunger";
    case PIRR_DEATH_EXHAUSTION: return "exhaustion";
    case PIRR_DEATH_WOUND:      return "wound";
    default:                    return "unknown";
    }
}

/* Display name of a need ("thirst", "hunger", "warmth", "fatigue");
 * "unknown" when need is out of range. */
static inline const char *
pirr_need_name(int need) {
    switch (need) {
    case PIRR_NEED_THIRST: return "thirst";
    case PIRR_NEED_HUNGER: return "hunger";
    case PIRR_NEED_WARMTH: return "warmth";
    case PIRR_NEED_FATIGUE: return "fatigue";
    default:               return "unknown";
    }
}

/* Item template of a kind (mass, nutrition); the kind field is set. */
pirr_item_t pirr_item_make(uint8_t kind);

/* Display name of an item kind. */
const char *pirr_item_name(uint8_t kind);

/* Total carried mass in kg. */
float pirr_entity_mass(const pirr_entity_t *e);

/* Add n items to the pack, all or nothing: returns n if they fit (cap
 * and PIRR_CARRY_LIMIT_KG), else 0 and the pack is unchanged. */
int pirr_entity_add(pirr_entity_t *e, const pirr_item_t *items, int n);

/* Items pickable on world tile (x, y): derived from the tile type and
 * the continuous values (pure function of seed + tile), 0 if the tile is
 * outside the window, harvested (PIRR_TILE_FLAG_HARVESTED) or has nothing
 * pickable (forest yields branches through `cut`, not `take`). Fills out
 * up to cap and returns the count. */
int pirr_tile_yield(const pirr_world_t *w, int x, int y,
                    pirr_item_t *out, int cap);

/* Branch items felled by `cut` on a forest tile (count from the tile
 * hash). Fills out up to cap, returns the count; 0 if not a forest tile. */
int pirr_tile_fell(const pirr_world_t *w, int x, int y,
                   pirr_item_t *out, int cap);

/* 1 if a 4-neighbour of (x, y) is water (a drinking spot), else 0. */
int pirr_tile_water_adjacent(const pirr_world_t *w, int x, int y);

#endif /* PIRR_ENTITY_H */
