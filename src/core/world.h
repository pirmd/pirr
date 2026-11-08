#ifndef PIRR_WORLD_H_
#define PIRR_WORLD_H_

/* Test world: a single fixed-size map generated from the seed by
 * the rlk worldgen pipeline. Continuous tile values live in a caller-owned
 * side grid over the same lattice (rlk's prescribed extension point for
 * dense per-tile game data); the rlk tile carries the classified type.
 * Every tile value is a pure function of (seed, wx, wy): the same world
 * tile has the same values in any map or chunk containing it. */

#include <stdint.h>

#include "rlk.h"

#define PIRR_WORLD_W 64
#define PIRR_WORLD_H 64

/* Game-defined values of rlk_tile_t.type. Zone order in the wg config must
 * match this enum (the zone index is stored as the tile type). */
typedef enum {
    PIRR_TILE_WATER = 0,
    PIRR_TILE_SAND,
    PIRR_TILE_GRASS,
    PIRR_TILE_FOREST,
    PIRR_TILE_ROCK,
    PIRR_TILE_COUNT
} pirr_tile_type_t;

/* Closed vector of continuous tile values, explicit units. Adding a value
 * is an explicit decision, not a reflex. The 0..1 fields (humidity,
 * fertility, cover) are in range by construction: sampled FBM fields are
 * in [0,1) and the derived fertility is a product of two such fields. */
typedef struct {
    float altitude;     /* m */
    float humidity;     /* 0..1 */
    float temperature;  /* deg C, annual mean */
    float fertility;    /* 0..1 */
    float cover;        /* 0..1 vegetation density */
} pirr_tile_vals_t;

/* Zone writer payload: lets the wg zone writer fill the side grid in the
 * same per-tile pass that writes the rlk tile. */
typedef struct {
    pirr_tile_vals_t *vals;
    int w;
} pirr_world_writer_t;

typedef struct {
    uint64_t             seed;
    rlk_wg_t             wg;
    rlk_tilemap_t        tm;     /* over the caller-provided tile buffer */
    pirr_tile_vals_t    *vals;   /* caller-provided, W*H entries */
    pirr_world_writer_t  writer;
} pirr_world_t;

/* Init the world from seed and fill the map. tile_buf must hold
 * PIRR_WORLD_W*PIRR_WORLD_H rlk_tile_t, vals_buf the same count of
 * pirr_tile_vals_t. Deterministic: same seed, same buffers content. */
void pirr_world_init(pirr_world_t *w, uint64_t seed,
                     rlk_tile_t *tile_buf, pirr_tile_vals_t *vals_buf);

/* Continuous values at world tile (x, y), NULL if outside the map. */
const pirr_tile_vals_t *pirr_world_vals(const pirr_world_t *w, int x, int y);

/* Tile at world tile (x, y), NULL if outside the map. */
static inline rlk_tile_t *
pirr_world_tile(pirr_world_t *w, int x, int y) {
    return rlk_tilemap_get(&w->tm, x, y);
}

#endif /* PIRR_WORLD_H_ */
