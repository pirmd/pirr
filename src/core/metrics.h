#ifndef PIRR_METRICS_H
#define PIRR_METRICS_H

/* Window metrics over a pirr_world_t: descriptive stats (kind stream,
 * per-field stats, walkable connectivity) plus the generator-contract
 * gate. Pure measurement: deterministic per (seed, diffs, window),
 * computed on demand, not part of the state hash. */

#include <stdint.h>

#include "world.h"

typedef struct {
    long tile_counts[PIRR_TILE_COUNT]; /* kind histogram of the window */
    float water_frac, land_frac; /* water / enterable fractions */
    float entropy;               /* rlk_stats_entropy of the histogram */
    float edge_frac;             /* rlk_stats_edge_frac of the kind stream */
    float pair_entropy;          /* rlk_stats_pair_entropy, bits/pair */
    int n_patches;               /* rlk_stats_patches, 4-conn */
    int speckle_tiles;           /* tiles of patches <= RLK_STATS_SPECKLE_K */
    int n_components, largest_component;  /* walkable 4-conn components */
    int largest_label;               /* label of the largest component */
    rlk_stats_field_t alt, hum, temp, fert;  /* cover == humidity: unmeasured */
} pirr_metrics_t;

/* Caller-owned scratch for pirr_world_metrics (no allocation in core). */
typedef struct {
    uint8_t stream[PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES]; /* kind stream */
    int pair_count[PIRR_TILE_COUNT * PIRR_TILE_COUNT]; /* pair_entropy */
    uint8_t seen[PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES]; /* comps flood */
    int stack[PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES]; /* patches + comps */
    uint8_t wbuf[PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES]; /* mask weights */
    int labels[PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES]; /* comps labeling */
    uint8_t wflags[PIRR_TILE_COUNT];                   /* enterable flags */
} pirr_metrics_scratch_t;

/* Fill *out with the metrics of the loaded window. scr is caller-owned,
 * sized for a PIRR_WINDOW_NTILES x PIRR_WINDOW_NTILES window. */
void pirr_world_metrics(const pirr_world_t *w, pirr_metrics_t *out,
                        pirr_metrics_scratch_t *scr);

/* Hard plausibility gate over the window metrics: the generator contract
 * only: fields inside their domain, walkable components coherent, one
 * component covering at least 1% of the window. Returns 1 if plausible,
 * 0 otherwise. Distribution choices (water share, entropy, clustering) are
 * not gated per window: a deep-land or all-ocean window is legitimate.
 * They are reviewed via the report diff and the fuzz report. */
int pirr_metrics_plausible(const pirr_world_t *w, const pirr_metrics_t *m);

#endif /* PIRR_METRICS_H */
