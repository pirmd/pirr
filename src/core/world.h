#ifndef PIRR_WORLD_H
#define PIRR_WORLD_H

/* Infinite chunked world on top of rlk_world_t. The fine layer is a pure
 * function of (seed, wx, wy) (chunks of PIRR_CHUNK tiles); the macro layer
 * (rlk_world_field) is consultable at any scale without generating fine
 * tiles. The sim only keeps a sliding window of chunks loaded around the
 * player. Continuous tile values live in a caller-owned side grid over the
 * same window lattice (rlk's prescribed extension point for dense per-tile
 * game data); the rlk tile carries the classified type. Every tile value
 * is a pure function of (seed, wx, wy): the same world tile has the same
 * values in any window or chunk containing it. */

#include <stdint.h>
#include <stdio.h>

#include "rlk.h"

#define PIRR_CHUNK     32                             /* chunk edge, tiles */
#define PIRR_WINDOW_CX 3                              /* loaded window, chunks */
#define PIRR_WINDOW_CY 3
#define PIRR_WINDOW_W  (PIRR_CHUNK * PIRR_WINDOW_CX)  /* window size, tiles */
#define PIRR_WINDOW_H  (PIRR_CHUNK * PIRR_WINDOW_CY)
#define PIRR_DIFF_CAP  1024                           /* max recorded tile diffs */
#define PIRR_SUM_CAP   1024                           /* chunk summary slots (pow2) */

#define PIRR_ALT_SCALE_M  1200.0f                     /* altitude field [0,1) -> m */
#define PIRR_SEA_LEVEL_M  (0.40f * PIRR_ALT_SCALE_M)  /* altitude below: water */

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

/* Game-defined rlk_tile_t.flags bits: traces posed on a tile. */
#define PIRR_TILE_FLAG_MARKED 0x01   /* a marker stands on the tile */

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
 * same per-tile pass that writes the rlk tile. The rect (origin + w*h) is
 * the fill target; tiles evaluated outside it (single-tile probes, spawn
 * scan) skip the side-grid write. */
typedef struct {
    pirr_tile_vals_t *vals;        /* borrowed: must outlive the world */
    int w, h;
    int origin_x, origin_y;
} pirr_world_writer_t;

/* Aggregated per-chunk summary, computed at window (re)generation from the
 * pure world plus the recorded diffs (single-tile evaluation + macro
 * fields), so a stored summary is bit-identical to a recomputation. The
 * flags/poi fields are future consumers' slots, present and zero for now;
 * last_visit is the action clock (seconds) of the last visit (0 = never),
 * stamped by pirr_world_sync. Not folded into the state hash. */
typedef struct {
    uint16_t tiles[PIRR_TILE_COUNT];  /* per-type tile counts */
    float alt_min, alt_max, alt_mean; /* m */
    float hum_min, hum_max, hum_mean; /* 0..1 */
    uint32_t flags;                   /* future: present, 0 */
    uint32_t poi;                     /* future: present, 0 */
    uint64_t last_visit;              /* action clock (s) of last visit */
} pirr_chunk_summary_t;

/* One slot of the bounded per-chunk summary table (hash + linear probing). */
typedef struct {
    int32_t cx, cy;
    uint8_t used;
    pirr_chunk_summary_t sum;
} pirr_chunk_rec_t;

typedef struct {
    uint64_t             seed;
    rlk_world_t          rw;       /* chunked world: macro layer + diffs */
    rlk_world_diff_t     diff_buf[PIRR_DIFF_CAP];
    rlk_tilemap_t        tm;       /* loaded window; tiles borrowed from the
                                    * caller's tile_buf: must outlive w */
    pirr_tile_vals_t    *vals;     /* borrowed: must outlive w;
                                    * PIRR_WINDOW_W*PIRR_WINDOW_H entries */
    pirr_chunk_rec_t    *sum_buf;  /* borrowed: must outlive w;
                                    * PIRR_SUM_CAP entries */
    pirr_world_writer_t  writer;
    int win_cx, win_cy;            /* chunk coords of the window origin */
    int win_valid;                 /* tm/vals hold the window at win_cx/cy */
} pirr_world_t;

/* Init the world from seed and load the window around the origin.
 * tile_buf must hold PIRR_WINDOW_W*PIRR_WINDOW_H rlk_tile_t, vals_buf the
 * same count of pirr_tile_vals_t, sum_buf PIRR_SUM_CAP pirr_chunk_rec_t.
 * All buffers are borrowed, not copied: they must outlive w.
 * Deterministic: same seed, same buffers content. */
void pirr_world_init(pirr_world_t *w, uint64_t seed,
                     rlk_tile_t *tile_buf, pirr_tile_vals_t *vals_buf,
                     pirr_chunk_rec_t *sum_buf);

/* Ensure the loaded window covers world tile (x, y): recentre the window
 * on the chunk containing (x, y) and regenerate it if that chunk moved.
 * Stamps last_visit = turn (action clock in seconds) on that chunk's
 * summary record. */
void pirr_world_sync(pirr_world_t *w, int x, int y, uint64_t turn);

/* Spawn search over the macro layer: first tile of a scan rect around the
 * world origin that is enterable, flat and near water. Returns 1 and sets
 * the out params, 0 if no tile qualifies. */
int pirr_world_spawn(pirr_world_t *w, int *out_x, int *out_y);

/* Record a tile modification (a "trace"): stored as a diff keyed by world
 * tile, applied on every (re)generation of the tile, its chunk or the
 * loaded window. If the tile is inside the loaded window, it is updated
 * immediately. Only the rlk tile is modified; the continuous vals stay a
 * pure function of (seed, wx, wy). Returns RLK_E_INVALID if the diff
 * list is full. */
rlk_err_t pirr_world_set(pirr_world_t *w, int wx, int wy, rlk_tile_t tile);

/* Serialize (seed + chunk + diffs + chunk summaries) to f / load them back
 * into w (after pirr_world_init with the same seed; the stored seed, chunk
 * and summary section are checked against w). pirr_world_load re-applies
 * the loaded diffs to the current window and refreshes the window chunks'
 * summaries while keeping the loaded last_visit values. Native-endian,
 * same-machine format: the rlk section (rlk_world_save / rlk_world_load)
 * followed by a pirr section. */
rlk_err_t pirr_world_save(const pirr_world_t *w, FILE *f);
rlk_err_t pirr_world_load(pirr_world_t *w, FILE *f);

/* Chunk summary inspector: fills *out with the summary of the chunk
 * containing world tile (x, y). Returns 1 if it comes from the stored
 * table (the chunk was loaded at least once), 0 if computed on demand
 * without storing (chunk never loaded). */
int pirr_world_summary(const pirr_world_t *w, int wx, int wy,
                       pirr_chunk_summary_t *out);

/* Descriptive metrics over the loaded window: type histogram + fractions,
 * the rlk_stats_raster stream bundle (entropy, edge_frac, pair_entropy,
 * n_patches, lzss_bits, compress_ratio), per-field min/max/mean/Moran over
 * the continuous values, and walkable connectivity (4-conn components +
 * largest). Deterministic per (seed, diffs, window position); computed on
 * demand (headless report, tests), not part of the state hash. */
typedef struct {
    float min, max, mean;
    float moran;                 /* rlk_stats_moran_i, 4-conn */
} pirr_field_stats_t;

typedef struct {
    long tiles[PIRR_TILE_COUNT]; /* type histogram of the window */
    float water_frac, land_frac; /* water / enterable fractions */
    rlk_stats_raster_t raster;   /* stream probes over the type raster */
    int n_components, largest_component;  /* walkable 4-conn components */
    pirr_field_stats_t alt, hum, temp, fert, cover;
} pirr_metrics_t;

/* Caller-owned scratch for pirr_world_metrics (no allocation in core). */
typedef struct {
    uint8_t stream[PIRR_WINDOW_W * PIRR_WINDOW_H];
    rlk_stats_ws_unit_t ws[RLK_STATS_WS_UNITS(PIRR_WINDOW_W, PIRR_WINDOW_H,
                                             PIRR_TILE_COUNT)];
    float fgrid[PIRR_WINDOW_W * PIRR_WINDOW_H];
    uint8_t wbuf[PIRR_WINDOW_W * PIRR_WINDOW_H];  /* mask weights */
    int labels[PIRR_WINDOW_W * PIRR_WINDOW_H];
    int fstack[PIRR_WINDOW_W * PIRR_WINDOW_H];    /* reused as hist below */
    uint8_t wflags[PIRR_TILE_COUNT];
} pirr_metrics_scratch_t;

/* Fill *out with the metrics of the loaded window. scr is caller-owned,
 * sized for a PIRR_WINDOW_W x PIRR_WINDOW_H window. */
void pirr_world_metrics(const pirr_world_t *w, pirr_metrics_t *out,
                        pirr_metrics_scratch_t *scr);

/* Hard plausibility gate over the window metrics: domain bounds and
 * playability only (water and land both present, fractions summing to 1,
 * fields ordered and inside their domain, raster stats in range, Moran in
 * [-1,1], one walkable component of at least 1% of the window). Returns 1
 * if plausible, 0 otherwise. How much water / how clustered the fields are
 * is a design choice: reviewed via the report diff, not asserted here. */
int pirr_metrics_plausible(const pirr_world_t *w, const pirr_metrics_t *m);

/* Continuous values at world tile (x, y), NULL if outside the loaded
 * window. */
const pirr_tile_vals_t *pirr_world_vals(const pirr_world_t *w, int x, int y);

/* Tile at world tile (x, y), NULL if outside the loaded window. */
static inline rlk_tile_t *
pirr_world_tile(pirr_world_t *w, int x, int y) {
    return rlk_tilemap_get(&w->tm, x, y);
}

/* 1 if a tile of this type can be stood on (water cannot), else 0. */
static inline int
pirr_tile_enterable(uint8_t type) {
    return type != PIRR_TILE_WATER;
}

#endif /* PIRR_WORLD_H */
