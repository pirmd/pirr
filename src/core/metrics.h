#ifndef PIRR_METRICS_H
#define PIRR_METRICS_H

/* Window metrics over a pirr_world_t: descriptive stats (kind stream,
 * per-field stats, walkable connectivity) plus the generator-contract
 * gate. Pure measurement: deterministic per (seed, diffs, window),
 * computed on demand, not part of the state hash. */

#include <stdint.h>

#include "world.h"

typedef struct {
    int tile_counts[PIRR_TILE_COUNT]; /* kind histogram of the window */
    float water_frac, land_frac; /* water / land fractions */
    float entropy;               /* histogram entropy, bits */
    float edge_frac;             /* share of adjacent pairs changing kind */
    float pair_entropy;          /* entropy of adjacent kind pairs, bits */
    int n_patches;               /* 4-conn patches of a same kind */
    int speckle_tiles;           /* tiles of patches <= RLK_STATS_SPECKLE_K */
    int n_components, largest_component; /* walkable 4-conn components */
    int largest_label;           /* label of the largest component, 0 if none */
    /* Per-field stats; cover duplicates humidity by construction,
     * so it is not measured. */
    rlk_stats_field_t altitude, humidity, temperature, fertility;
} pirr_metrics_t;

/* pirr_metrics_scratch_t is caller-owned scratch for pirr_world_metrics
 * (no allocation in core). */
typedef struct {
    uint8_t stream[PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES]; /* kind stream */
    int pair_count[PIRR_TILE_COUNT * PIRR_TILE_COUNT]; /* pair entropy */
    uint8_t seen[PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES]; /* patches seen */
    int stack[PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES]; /* flood scratch */
    uint8_t wbuf[PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES]; /* walkable mask */
    int labels[PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES]; /* component labels */
} pirr_metrics_scratch_t;

/* pirr_world_metrics fills *out with the metrics of the loaded window.
 * scr is caller-owned, sized for a PIRR_WINDOW_NTILES x PIRR_WINDOW_NTILES
 * window; on return scr->labels holds the scan-order component labelling,
 * read back by pirr_metrics_in_largest. */
void pirr_world_metrics(const pirr_world_t *w, pirr_metrics_t *out,
                        pirr_metrics_scratch_t *scr);

/* pirr_metrics_in_largest reports whether the tile at (x, y) is part of
 * the largest walkable component. Reads back pirr_world_metrics's
 * labelling; 0 for a tile outside the loaded window. */
static inline int
pirr_metrics_in_largest(const pirr_world_t *w, const pirr_metrics_t *met,
                        const pirr_metrics_scratch_t *scr, int x, int y) {
    const int pi = rlk_tilemap_index(&w->tm, x, y);
    return pi >= 0 && scr->labels[pi] == met->largest_label;
}

/* pirr_metrics_plausible is the hard plausibility gate over the window
 * metrics: the generator contract only (fields in domain, components
 * coherent, one covering at least 1% of the window). Returns 1 if
 * plausible, 0 otherwise; distribution choices are not gated per window
 * (a deep-land or all-ocean window is legitimate). */
int pirr_metrics_plausible(const pirr_metrics_t *m);

#endif /* PIRR_METRICS_H */
