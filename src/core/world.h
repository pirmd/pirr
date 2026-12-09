#ifndef PIRR_WORLD_H
#define PIRR_WORLD_H

/* Infinite chunked world on top of rlk_world_t, in two layers: macro
 * fields (rlk_world_field) at any scale, and fine tiles in PIRR_CHUNK
 * chunks. Both are pure functions of (seed, wx, wy). World model and
 * window layout: doc/architecture.md. */

#include <stdint.h>
#include <stdio.h>

#include "rlk.h"

#define PIRR_CHUNK     32                               /* chunk edge, tiles */
#define PIRR_WINDOW_C  3                               /* window edge, chunks */
#define PIRR_WINDOW_W  (PIRR_CHUNK * PIRR_WINDOW_C)     /* window size, tiles */
#define PIRR_WINDOW_H  (PIRR_CHUNK * PIRR_WINDOW_C)
/* Lattice-noise cache slots for wg field sampling: 16 B per slot, so
 * 1 << 16 slots = 1 MiB, covering one 96x96 window fill (about 17k unique
 * lattice points over the 3 fields). Pure memoization: bit-identical
 * output, faster fills. */
#define PIRR_NOISE_CACHE_CAP (1 << 16)
/* Recording cap of the tile-diff list, not a sim limit: past it
 * rlk_world_set fails and sim.c asserts (SIGABRT). The 256-step fuzz
 * policy stays below it; a longer AFL input may cross it, and AFL records
 * the abort as a crash -- intended signal. */
#define PIRR_DIFF_CAP  1024
#define PIRR_SUM_CAP   1024                             /* slots, pow2 */

#define PIRR_ALT_SCALE_M  1200.0f                       /* field [0,1) -> m */
#define PIRR_SEA_LEVEL_M  (0.40f * PIRR_ALT_SCALE_M)    /* below: water */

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
#define PIRR_TILE_FLAG_MARKED     0x01   /* a marker stands on the tile */
#define PIRR_TILE_FLAG_HARVESTED  0x02   /* the pickables were taken */
#define PIRR_TILE_FLAG_ALL (PIRR_TILE_FLAG_MARKED | PIRR_TILE_FLAG_HARVESTED)

/* 4-neighbourhood offsets (E, W, S, N), shared by the spawn scan, water
 * adjacency and tests: pirr_nb4(i, 0) is dx, pirr_nb4(i, 1) is dy. */
static inline int
pirr_nb4(int i, int axis) {
    static const int nb[4][2] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1} };
    return nb[i][axis];
}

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
 * same per-tile pass that writes the rlk tile. area is the fill target
 * (world tiles); tiles evaluated outside it (single-tile probes, spawn
 * scan) skip the side-grid write. */
typedef struct {
    pirr_tile_vals_t *vals;        /* borrowed: must outlive the world */
    rlk_rect_t area;               /* fill target, world tiles */
} pirr_world_writer_t;

/* Aggregated per-chunk summary, stored as the opaque payload of the
 * rlk_world_chunks_t record table (see world.c). Computed at window
 * (re)generation from the pure world plus the recorded diffs (single-tile
 * evaluation + macro fields), so a stored summary is bit-identical to a
 * recomputation. The visit clock (last_visit) lives in the rlk record
 * header, not here. Not folded into the state hash. */
typedef struct {
    uint16_t tiles[PIRR_TILE_COUNT];  /* per-type tile counts */
    float alt_min, alt_max, alt_mean; /* m */
    float hum_min, hum_max, hum_mean; /* 0..1 */
} pirr_chunk_summary_t;

/* Caller-provided world buffers, borrowed (not copied) by pirr_world_t:
 * they must outlive it. The sizes are fixed here, once. */
typedef struct {
    rlk_tile_t       tile[PIRR_WINDOW_W * PIRR_WINDOW_H];
    pirr_tile_vals_t vals[PIRR_WINDOW_W * PIRR_WINDOW_H];
    union {   /* 8-aligned storage for the rlk chunk record table */
        uint64_t align;
        uint8_t b[PIRR_SUM_CAP * (sizeof(rlk_world_rec_t) +
                                  sizeof(pirr_chunk_summary_t) + 7)];
    } sum;
    union {   /* 8-aligned slots for the rlk lattice-noise cache */
        uint64_t align;
        rlk_noise_cache_entry_t slots[PIRR_NOISE_CACHE_CAP];
    } noise_cache;
} pirr_world_buffers_t;

typedef struct {
    uint64_t             seed;
    rlk_world_t          rw;       /* chunked world: macro layer + diffs */
    rlk_world_diff_t     diff_buf[PIRR_DIFF_CAP];
    rlk_tilemap_t        tm;       /* loaded window; tiles borrowed from the
                                    * caller's buffers: must outlive w */
    pirr_tile_vals_t    *vals;     /* borrowed from the caller's buffers */
    rlk_world_chunks_t   chunks;   /* record table over the caller's sum buf */
    rlk_noise_cache_t    noise_cache; /* lattice memo over the caller's buf */
    pirr_world_writer_t  writer;
    int win_cx, win_cy;            /* chunk coords of the window origin */
    int win_valid;                 /* tm/vals hold the window at win_cx/cy */
} pirr_world_t;

/* Init the world from seed and load the window around the origin.
 * buf is borrowed, not copied: it must outlive w.
 * Deterministic: same seed, same buffers content. */
void pirr_world_init(pirr_world_t *w, uint64_t seed, pirr_world_buffers_t *buf);

/* Same setup, but the window is NOT loaded yet (win_valid = 0): the first
 * pirr_world_sync does one full regen. Used by pirr_sim_init, which syncs
 * on the spawn right away -- one 96x96 fill per init instead of two. */
void pirr_world_init_lazy(pirr_world_t *w, uint64_t seed,
                          pirr_world_buffers_t *buf);

/* Ensure the loaded window covers world tile (x, y): recentre the window
 * on the chunk containing (x, y) and regenerate it if that chunk moved
 * (always on the first call after pirr_world_init_lazy). Stamps
 * last_visit = turn (action clock in seconds) on that chunk's record
 * (rlk_world_chunk_visit). */
void pirr_world_sync(pirr_world_t *w, int x, int y, uint64_t turn);

/* Action clock (s) of the last visit of the chunk containing (x, y);
 * 0 if that chunk has no record. */
uint64_t pirr_world_last_visit(const pirr_world_t *w, int wx, int wy);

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
 * and summary section are checked against w). Loaded diffs are validated
 * before any re-application (type < PIRR_TILE_COUNT, only defined flag
 * bits): a corrupted save returns RLK_E_INVALID with an empty diff list.
 * pirr_world_load re-applies the loaded diffs to the current window and
 * refreshes the window chunks' summaries while keeping the loaded
 * last_visit values. Little-endian format (rlk serialize.h), portable
 * across machines: the rlk section (rlk_world_save / rlk_world_load)
 * followed by a pirr section. */
rlk_err_t pirr_world_save(const pirr_world_t *w, FILE *f);
rlk_err_t pirr_world_load(pirr_world_t *w, FILE *f);

/* Chunk summary inspector: fills *out with the summary of the chunk
 * containing world tile (x, y). Returns 1 if it comes from the stored
 * table (the chunk was loaded at least once), 0 if computed on demand
 * without storing (chunk never loaded). */
int pirr_world_summary(const pirr_world_t *w, int wx, int wy,
                       pirr_chunk_summary_t *out);

/* Continuous values at world tile (x, y), NULL if outside the loaded
 * window. */
const pirr_tile_vals_t *pirr_world_vals(const pirr_world_t *w, int x, int y);

/* Tile at world tile (x, y), NULL if outside the loaded window. */
static inline rlk_tile_t *
pirr_world_tile(pirr_world_t *w, int x, int y) {
    return rlk_tilemap_get(&w->tm, x, y);
}

/* Tile at world (x, y) even outside the loaded window: in-window tiles are
 * read from the window, outside tiles are evaluated on the spot (pure
 * worldgen + recorded diffs, no state change, not folded into the hash).
 * Read-only accessor, for rendering beyond the window. */
rlk_tile_t pirr_world_tile_any(pirr_world_t *w, int x, int y);

/* Altitude in meters at world (x, y), inside or outside the window. */
float pirr_world_alt_any(const pirr_world_t *w, int x, int y);

/* 1 if a tile of this type can be stood on (water cannot), else 0. */
static inline int
pirr_tile_enterable(uint8_t type) {
    return type != PIRR_TILE_WATER;
}

/* Lowercase ASCII name of a tile type ("water", "sand", ...); NULL when
 * type >= PIRR_TILE_COUNT. */
const char *pirr_tile_name(uint8_t type);

#endif /* PIRR_WORLD_H */
