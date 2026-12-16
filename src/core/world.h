#ifndef PIRR_WORLD_H
#define PIRR_WORLD_H

/* Infinite chunked world on top of rlk_world_t: coarse fields
 * (rlk_world_field) queried at any coordinate, fine tiles in
 * PIRR_CHUNK_SIZE chunks. Both are pure functions of (seed, wx, wy);
 * diffs add the write layer. */

#include <stdint.h>
#include <stdio.h>

#include "rlk.h"

#define PIRR_CHUNK_SIZE     32                      /* chunk side, tiles */
#define PIRR_WINDOW_NCHUNKS 3                       /* window side, chunks */
#define PIRR_WINDOW_NTILES  (PIRR_CHUNK_SIZE * PIRR_WINDOW_NCHUNKS)

/* PIRR_NOISE_CACHE_CAP: lattice-noise memo for wg field sampling, sized
 * to cover one window fill (about 17k unique lattice points over the
 * 3 fields). */
#define PIRR_NOISE_CACHE_CAP (1 << 16)
/* PIRR_DIFF_CAP: max distinct modified tiles the world remembers (diff
 * list). Past it sim.c asserts on purpose rather than drop a tile write;
 * the SIGABRT doubles as the fuzz crash signal. */
#define PIRR_DIFF_CAP  (1 << 10)
/* PIRR_SUM_CAP: per-chunk summaries kept in the record table; past it
 * they are recomputed on demand. */
#define PIRR_SUM_CAP   (1 << 10)

/* Worldgen tuning. Thresholds are field values in [0,1) */
#define PIRR_SEA_LEVEL     0.40f    /* altitude below: water */
#define PIRR_BEACH_LEVEL   0.45f    /* altitude up to: sand */
#define PIRR_ROCK_LEVEL    0.80f    /* altitude above: rock */
#define PIRR_FOREST_HUM    0.55f    /* humidity above: forest */

#define PIRR_ALT_SCALE_M  1200.0f   /* field [0,1) -> m */
#define PIRR_SEA_LEVEL_M  (PIRR_SEA_LEVEL * PIRR_ALT_SCALE_M)

/* pirr_tile_kind_t: game-defined values of rlk_tile_t.kind. */
typedef enum {
    PIRR_TILE_WATER = 0,
    PIRR_TILE_SAND,
    PIRR_TILE_GRASS,
    PIRR_TILE_FOREST,
    PIRR_TILE_ROCK,
    PIRR_TILE_COUNT
} pirr_tile_kind_t;

/* pirr_tile_kind_name returns the display name of a tile kind;
 * "unknown" outside the enum. */
static inline const char *
pirr_tile_kind_name(pirr_tile_kind_t kind) {
    switch (kind) {
    case PIRR_TILE_WATER:  return "water";
    case PIRR_TILE_SAND:   return "sand";
    case PIRR_TILE_GRASS:  return "grass";
    case PIRR_TILE_FOREST: return "forest";
    case PIRR_TILE_ROCK:   return "rock";
    default:               return "unknown";
    }
}

/* pirr_tile_enterable returns 1 if a tile of this kind can be stood on
 * (water cannot), else 0. Takes the raw kind byte: a bad save can hold
 * unknown values. */
static inline int
pirr_tile_enterable(uint8_t kind) {
    return kind != PIRR_TILE_WATER;
}

/* Game-defined rlk_tile_t.flags bits: traces left on a tile. */
#define PIRR_TILE_FLAG_MARKED     0x01   /* a marker stands on the tile */
#define PIRR_TILE_FLAG_HARVESTED  0x02   /* the pickables were taken */

/* pirr_tile_vals_t: continuous tile values, explicit units; the 0..1
 * fields (humidity, fertility, cover) are in range by construction, so
 * nothing clamps them (see world.c). */
typedef struct {
    float altitude;     /* m */
    float humidity;     /* 0..1 */
    float temperature;  /* deg C, annual mean */
    float fertility;    /* 0..1 */
    float cover;        /* 0..1 vegetation density */
} pirr_tile_vals_t;

/* pirr_vals_target_t: zone-writer payload -- the vals grid a fill writes
 * to, and the world rect it covers, so vals are filled in the same pass
 * as the tiles. Tiles evaluated outside the rect (probes, spawn scan)
 * skip the vals write. */
typedef struct {
    pirr_tile_vals_t *vals;
    rlk_rect_t       area;
} pirr_vals_target_t;

/* pirr_chunk_summary_t: aggregated stats of one chunk, payload of the
 * rlk_world_chunks_t record table (world.c). A stored summary is
 * bit-identical to a recomputation from the pure world plus the recorded
 * diffs, so it can also be computed on demand; not folded into the hash
 * (the visit clock lives in the rlk record header). */
typedef struct {
    uint16_t tile_counts[PIRR_TILE_COUNT];  /* per-kind tile counts */
    float altitude_min, altitude_max, altitude_mean;  /* m */
    float humidity_min, humidity_max, humidity_mean;  /* 0..1 */
} pirr_chunk_summary_t;

/* pirr_world_buffers_t: caller-provided buffers, borrowed by
 * pirr_world_t -- they must outlive it. Sizes are the caps of this
 * header, not init parameters. */
typedef struct {
    rlk_tile_t       tile[PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES];
    pirr_tile_vals_t vals[PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES];
    /* Raw-byte arena for the rlk chunks table (opaque summary payload,
     * stride owned by rlk); the never-read uint64_t is the C99 way to
     * get the 8-aligned bytes rlk_world_chunks_init asserts. */
    union {
        uint64_t align;
        uint8_t b[RLK_WORLD_CHUNKS_BYTES(PIRR_SUM_CAP,
                                         sizeof(pirr_chunk_summary_t))];
    } sum;
    rlk_noise_cache_entry_t noise_slots[PIRR_NOISE_CACHE_CAP];
} pirr_world_buffers_t;

typedef struct {
    uint64_t             seed;
    rlk_world_t          rw;       /* coarse fields + diff list */
    rlk_world_diff_t     diff_buf[PIRR_DIFF_CAP];
    rlk_tilemap_t        tm;       /* loaded window (tiles in buf->tile) */
    pirr_tile_vals_t    *vals;     /* window vals (in buf->vals) */
    rlk_world_chunks_t   chunks;   /* summary records (in buf->sum) */
    rlk_noise_cache_t    noise_cache; /* field memo (buf->noise_slots) */
    pirr_vals_target_t   vals_target; /* zone-writer target, rewired per fill */
    int win_cx, win_cy;            /* chunk coords of the window origin */
    int win_valid;                 /* tm/vals hold the window at win_cx/cy */
} pirr_world_t;

/* pirr_world_init configures the generator and the tables from seed; the
 * window is not loaded yet (pirr_world_tile/vals return NULL) until the
 * first pirr_world_sync. pirr_sim_init syncs on the spawn tile right
 * away: one window fill per init, not two. buf is borrowed, not copied:
 * it must outlive w. */
void pirr_world_init(pirr_world_t *w, uint64_t seed, pirr_world_buffers_t *buf);

/* pirr_world_sync ensures the loaded window covers world tile (x, y):
 * recentre on the chunk containing it, regenerating when that chunk
 * moved, and stamp last_visit = turn (action clock, s) on the chunk's
 * record. */
void pirr_world_sync(pirr_world_t *w, int x, int y, uint64_t turn);

/* pirr_world_last_visit returns the action clock (s) of the last visit
 * of the chunk containing (x, y); 0 if that chunk has no record. */
uint64_t pirr_world_last_visit(const pirr_world_t *w, int wx, int wy);

/* pirr_world_summary fills *out with the summary of the chunk containing
 * world tile (x, y). Returns 1 when it comes from the record table (chunk
 * loaded at least once), 0 when computed on demand without storing. */
int pirr_world_summary(const pirr_world_t *w, int wx, int wy,
                       pirr_chunk_summary_t *out);

/* pirr_world_set records a tile modification (a "trace") as a diff keyed
 * by world tile, re-applied on every regeneration of the tile, its chunk
 * or the window; an in-window tile is updated immediately. Only the rlk
 * tile changes: vals stay a pure function of (seed, wx, wy). Returns
 * RLK_E_FULL when the diff list is full. */
rlk_err_t pirr_world_set(pirr_world_t *w, int wx, int wy, rlk_tile_t tile);

/* pirr_world_save saves the world (seed, chunk size, diffs, summaries)
 * to f; pirr_world_load loads it back after pirr_world_init, checking the
 * stored seed, chunk size and summary section. Load validates the diffs
 * (kind, flag bits) before re-application: a corrupted save returns
 * RLK_E_INVALID with an empty diff list. */
rlk_err_t pirr_world_save(const pirr_world_t *w, FILE *f);
rlk_err_t pirr_world_load(pirr_world_t *w, FILE *f);

/* pirr_world_spawn searches the coarse layer: first tile of a scan rect
 * around the world origin that is enterable, flat and near water.
 * Returns 1 and sets the out params, 0 if no tile qualifies. Works
 * without a loaded window, like tile_anywhere/alt_anywhere below. */
int pirr_world_spawn(pirr_world_t *w, int *out_x, int *out_y);

/* pirr_world_tile returns the tile at world tile (x, y), NULL if outside
 * the loaded window (or before the first pirr_world_sync). Read-only:
 * tile writes go through pirr_world_set. */
static inline const rlk_tile_t *
pirr_world_tile(const pirr_world_t *w, int x, int y) {
    return w->win_valid ? rlk_tilemap_get(&w->tm, x, y) : NULL;
}

/* pirr_world_vals returns the continuous values at world tile (x, y),
 * NULL if outside the loaded window (or before the first
 * pirr_world_sync); a parallel layer over the tilemap, same index. */
static inline const pirr_tile_vals_t *
pirr_world_vals(const pirr_world_t *w, int x, int y) {
    if (!w->win_valid)
        return NULL;
    const int i = rlk_tilemap_index(&w->tm, x, y);
    return i < 0 ? NULL : &w->vals[i];
}

/* pirr_world_tile_anywhere returns the tile at world (x, y) even outside
 * the window: read from the loaded window inside, evaluated on the spot
 * outside (worldgen + diffs). No state change, not folded into the hash;
 * for rendering beyond the window. */
rlk_tile_t pirr_world_tile_anywhere(const pirr_world_t *w, int x, int y);

/* pirr_world_alt_anywhere returns the altitude in meters at world (x, y),
 * inside or outside the window. */
float pirr_world_alt_anywhere(const pirr_world_t *w, int x, int y);

/* pirr_world_water_adjacent returns 1 if a 4-neighbour of (x, y) is water
 * (a drinking spot), else 0. */
int pirr_world_water_adjacent(const pirr_world_t *w, int x, int y);

#endif /* PIRR_WORLD_H */
