#ifndef PIRR_ENTITY_H
#define PIRR_ENTITY_H

/* Entities on top of rlk_entity_t: needs, a wound and a pack per
 * actor. The player is entity 0; nothing special-cases it. */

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

/* Display name of a need; "unknown" outside the enum. */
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

/* Display tier of a reservoir value: P0 >= 0.70, P1 >= 0.40, P2 >= 0.15,
 * P3 below. Not display-only: the sim keys its rules on the tiers. */
static inline int
pirr_need_tier(float v) {
    if (v >= 0.70f) return 0;
    if (v >= 0.40f) return 1;
    if (v >= 0.15f) return 2;
    return 3;
}

/* A wound is a state machine over a severity: a hit opens it FRESH
 * (not healable until cleaned), water care CLEANS it, an untended
 * FRESH wound festers into INFECTED (worsens only, never heals,
 * mortal at the severity cap) and a CLEANED wound on a resting entity
 * heals back down to NONE. */
typedef enum {
    PIRR_WOUND_NONE = 0,
    PIRR_WOUND_FRESH,
    PIRR_WOUND_CLEANED,
    PIRR_WOUND_INFECTED,
    PIRR_WOUND_COUNT
} pirr_wound_state_t;

#define PIRR_WOUND_SEV_MAX 3

typedef struct {
    uint8_t state;     /* pirr_wound_state_t */
    uint8_t severity;  /* 0..PIRR_WOUND_SEV_MAX, 0 exactly when NONE */
} pirr_wound_t;

/* Display name of a wound state; "unknown" outside the enum. */
static inline const char *
pirr_wound_state_name(uint8_t state) {
    switch (state) {
    case PIRR_WOUND_NONE:     return "none";
    case PIRR_WOUND_FRESH:    return "fresh";
    case PIRR_WOUND_CLEANED:  return "cleaned";
    case PIRR_WOUND_INFECTED: return "infected";
    default:                  return "unknown";
    }
}

typedef enum {
    PIRR_DEATH_NONE = 0,
    PIRR_DEATH_COLD,
    PIRR_DEATH_THIRST,
    PIRR_DEATH_HUNGER,
    PIRR_DEATH_EXHAUSTION,
    PIRR_DEATH_WOUND,
    PIRR_DEATH_COUNT
} pirr_death_cause_t;

/* Display name of a death cause; "unknown" outside the enum. */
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

typedef enum {
    PIRR_ITEM_BERRY = 0,
    PIRR_ITEM_BRANCH,
    PIRR_ITEM_STONE,
    PIRR_ITEM_COUNT
} pirr_item_kind_t;

typedef struct {
    uint8_t kind;      /* pirr_item_kind_t */
    float   mass_kg;
    float   nutrition; /* hunger restored when eaten, 0 = not edible */
} pirr_item_t;

/* Display name of an item kind; "unknown" outside the enum. */
static inline const char *
pirr_item_name(uint8_t kind) {
    switch (kind) {
    case PIRR_ITEM_BERRY:  return "berries";
    case PIRR_ITEM_BRANCH: return "branch";
    case PIRR_ITEM_STONE:  return "stone";
    default:               return "unknown";
    }
}

#define PIRR_INV_CAP         32
#define PIRR_CARRY_LIMIT_KG  15.0f

typedef struct {
    rlk_entity_t base;          /* world position, in tiles */
    pirr_needs_t needs;
    pirr_wound_t wound;
    uint8_t      dead;          /* 1 once a need or the wound killed it */
    uint8_t      dead_cause;    /* pirr_death_cause_t, NONE while alive */
    uint8_t      n_inv;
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

typedef struct {
    const pirr_tile_vals_t *tile;  /* the tile under the entity */
    int      active;       /* moved this action: metabolic heat, effort */
    int      resting;      /* resting: fatigue recovers, drains halve */
    float    load01;       /* carried mass over PIRR_CARRY_LIMIT_KG */
    float    cover_bonus;  /* branch-bed insulation (a `sleep` with branches) */
} pirr_needs_ctx_t;

/* Advance the needs of one entity by dt seconds of action clock,
 * clamped to [0,1]. Warmth is not a drain: it relaxes toward an
 * equilibrium of felt temperature, cover and effort -- negative on a
 * cold night, so warmth sinks to 0 and the caller flags death. The
 * drain model and rates: doc/entity.md. */
void pirr_needs_update(pirr_needs_t *n, const pirr_wound_t *wound,
                       uint64_t dt, const pirr_needs_ctx_t *ctx);

/* 1 if moving under these needs on this tile risks a wound: fatigue
 * tier >= 2 on wet (humidity >= 0.7) or rough ground. */
int pirr_move_risky(const pirr_needs_t *n, const pirr_tile_vals_t *v,
                    int rough);

/* Advance a wound by dt seconds of action clock: the
 * pirr_wound_state_t machine, rolled per hour per mille from
 * (seed, turn, id, stage) -- no PRNG state. Returns PIRR_DEATH_WOUND
 * when an infected wound at the severity cap worsens again, else
 * PIRR_DEATH_NONE. */
uint8_t pirr_wound_update(pirr_wound_t *w, uint64_t seed, uint64_t turn,
                          int id, uint64_t dt, int resting);

/* Deterministic hit roll (per-mille chance pm, hashed from seed, turn
 * and id -- no PRNG state): severity +1 up to PIRR_WOUND_SEV_MAX,
 * and a non-infected wound reopens FRESH. */
void pirr_wound_roll(uint64_t seed, uint64_t turn, int id, unsigned pm,
                     pirr_wound_t *w);

/* Item template of a kind (mass, nutrition); the kind field is set. */
pirr_item_t pirr_item_make(uint8_t kind);

/* Total carried mass in kg. */
float pirr_entity_mass(const pirr_entity_t *e);

/* Add n items to the pack, all or nothing: returns n if they fit (cap
 * and PIRR_CARRY_LIMIT_KG), else 0 and the pack is unchanged. */
int pirr_entity_add(pirr_entity_t *e, const pirr_item_t *items, int n);

/* Items pickable on world tile (x, y): a pure function of the seed
 * and the tile. Returns 0 outside the window, on a harvested tile
 * (PIRR_TILE_FLAG_HARVESTED) or with nothing pickable (forest yields
 * branches through `cut`, not `take`). Fills out up to cap, returns
 * the count. */
int pirr_tile_yield(const pirr_world_t *w, int x, int y,
                    pirr_item_t *out, int cap);

/* Branch items felled by `cut` on a forest tile. Fills out up to cap,
 * returns the count; 0 if not a forest tile. */
int pirr_tile_fell(const pirr_world_t *w, int x, int y,
                   pirr_item_t *out, int cap);

#endif /* PIRR_ENTITY_H */
