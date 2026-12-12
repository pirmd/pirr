#include <assert.h>
#include <stddef.h>
#include <string.h>

#include "metrics.h"

/* Byte offset of measured field f (0=altitude..3=fertility) in
 * pirr_tile_vals_t, for the strided rlk_stats_field calls below. cover is
 * not measured: it is identical to humidity (see the vals fill in
 * world.c). */
static const size_t field_off[4] = {
    offsetof(pirr_tile_vals_t, altitude),
    offsetof(pirr_tile_vals_t, humidity),
    offsetof(pirr_tile_vals_t, temperature),
    offsetof(pirr_tile_vals_t, fertility)
};

void
pirr_world_metrics(const pirr_world_t *w, pirr_metrics_t *out,
                   pirr_metrics_scratch_t *scr) {
    assert(w && out && scr);
    const int W = w->tm.w, H = w->tm.h;
    const int n = W * H;
    assert(W <= PIRR_WINDOW_NTILES && H <= PIRR_WINDOW_NTILES);

    /* Type stream + histogram in one pass; the rlk_stats kernels below
     * read the stream in place. */
    uint32_t counts[PIRR_TILE_COUNT] = { 0 };
    for (int i = 0; i < n; i++) {
        const uint8_t t = w->tm.tiles[i].kind;
        scr->stream[i] = t;
        counts[t]++;
    }
    for (int t = 0; t < PIRR_TILE_COUNT; t++)
        out->tile_counts[t] = counts[t];
    out->water_frac = (float)counts[PIRR_TILE_WATER] / (float)n;
    out->land_frac = (float)((long)n - (long)counts[PIRR_TILE_WATER]) / (float)n;
    out->entropy = rlk_stats_entropy(counts, PIRR_TILE_COUNT);
    out->edge_frac = rlk_stats_edge_frac(scr->stream, W, H);
    out->pair_entropy =
        rlk_stats_pair_entropy(scr->stream, W, H, PIRR_TILE_COUNT,
                               scr->pair_count);
    out->n_patches =
        rlk_stats_patches(scr->stream, W, H, scr->seen, scr->stack,
                          &out->speckle_tiles);

    /* Per-field stats read in place (strided, no gather copy). */
    rlk_stats_field_t *fs[4] = { &out->alt, &out->hum, &out->temp,
                                 &out->fert };
    for (int f = 0; f < 4; f++)
        rlk_stats_field((const float *)(const void *)
                        ((const char *)w->vals + field_off[f]),
                        sizeof w->vals[0], W, H, fs[f]);

    /* Walkable connectivity: one 4-conn labelling of the enterable types
     * (scan order, labels 1..ncomp in scr->labels, consumed by the
     * pirr-cli reports for the in_largest checks); the stats are derived
     * from the labels by counting -- same values as a second
     * rlk_stats_components pass (first max label wins, strict >), at half
     * the flood work. scr->stack is reused as the per-label counts: the
     * flood is finished. */
    for (int t = 0; t < PIRR_TILE_COUNT; t++)
        scr->wflags[t] = (uint8_t)pirr_tile_enterable((uint8_t)t);
    for (int i = 0; i < n; i++)
        scr->wbuf[i] = scr->wflags[scr->stream[i]] ? 255 : 0;
    rlk_mask_t m = { .lattice = rlk_tilemap_lattice(&w->tm),
                     .weights = scr->wbuf };
    const int ncomp = rlk_mask_components(&m, scr->labels, scr->stack);
    out->n_components = ncomp;
    out->largest_component = 0;
    out->largest_label = 0;
    int *cnt = scr->stack;   /* ncomp <= n, buffer holds n ints */
    for (int l = 0; l < ncomp; l++)
        cnt[l] = 0;
    for (int i = 0; i < n; i++)
        if (scr->labels[i])
            cnt[scr->labels[i] - 1]++;
    for (int l = 0; l < ncomp; l++)
        if (cnt[l] > out->largest_component) {
            out->largest_component = cnt[l];
            out->largest_label = l + 1;
        }
}

int
pirr_metrics_plausible(const pirr_world_t *w, const pirr_metrics_t *m) {
    assert(w && m);
    const int n = w->tm.w * w->tm.h;
    const float eps = 1e-6f;
    /* Generator contract only; tests are written !(x >= lo) so a NaN fails.
     * Distribution choices (water share, entropy, clustering) are not
     * gated per window; see the comment in metrics.h. */
    if (!(m->alt.min >= 0.0f) || !(m->alt.max <= PIRR_ALT_SCALE_M + 1e-3f))
        return 0;
    if (!(m->hum.min >= 0.0f) || !(m->hum.max <= 1.0f + eps))
        return 0;
    if (!(m->fert.min >= 0.0f) || !(m->fert.max <= 1.0f + eps))
        return 0;
    const long walkable = n - m->tile_counts[PIRR_TILE_WATER];
    if (m->n_components < 1 || m->n_components > walkable)
        return 0;
    /* One walkable component must cover at least 1% of the window, else the
     * spawn neighbourhood is a puddle. */
    if (m->largest_component < n / 100 || m->largest_component > walkable)
        return 0;
    return 1;
}
