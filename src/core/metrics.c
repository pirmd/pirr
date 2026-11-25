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
    assert(W <= PIRR_WINDOW_W && H <= PIRR_WINDOW_H);

    /* Type stream + histogram in one pass; the rlk_stats kernels below
     * read the stream in place. */
    uint32_t counts[PIRR_TILE_COUNT] = { 0 };
    for (int i = 0; i < n; i++) {
        const uint8_t t = w->tm.tiles[i].type;
        scr->stream[i] = t;
        counts[t]++;
    }
    for (int t = 0; t < PIRR_TILE_COUNT; t++)
        out->tiles[t] = counts[t];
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

    /* Walkable connectivity: 4-conn components of the enterable mask. */
    for (int t = 0; t < PIRR_TILE_COUNT; t++)
        scr->wflags[t] = (uint8_t)pirr_tile_enterable((uint8_t)t);
    rlk_tile_props_t props = { .flags = scr->wflags, .ntypes = PIRR_TILE_COUNT };
    rlk_mask_t m = { .lattice = rlk_tilemap_lattice(&w->tm),
                     .weights = scr->wbuf };
    const rlk_err_t me = rlk_mask_from_tilemap(&m, &w->tm, &props, 1, NULL);
    assert(me == RLK_OK);   /* no call inside assert (NDEBUG safety) */
    out->n_components = rlk_mask_components(&m, scr->labels, scr->fstack);
    int *hist = scr->fstack;   /* free once rlk_mask_components has returned */
    memset(hist, 0, (size_t)(out->n_components + 1) * sizeof(int));
    for (int i = 0; i < n; i++)
        if (scr->labels[i] > 0)
            hist[scr->labels[i]]++;
    out->largest_component = 0;
    out->largest_label = 0;
    for (int c = 1; c <= out->n_components; c++)
        if (hist[c] > out->largest_component) {
            out->largest_component = hist[c];
            out->largest_label = c;
        }
}

int
pirr_metrics_plausible(const pirr_world_t *w, const pirr_metrics_t *m) {
    assert(w && m);
    const int n = w->tm.w * w->tm.h;
    const float eps = 1e-6f;
    /* Generator contract only; tests are written !(x >= lo) so a NaN fails.
     * Distribution choices (water share, entropy, clustering) are not
     * gated per window — see the comment in metrics.h. */
    if (!(m->alt.min >= 0.0f) || !(m->alt.max <= PIRR_ALT_SCALE_M + 1e-3f))
        return 0;
    if (!(m->hum.min >= 0.0f) || !(m->hum.max <= 1.0f + eps))
        return 0;
    if (!(m->fert.min >= 0.0f) || !(m->fert.max <= 1.0f + eps))
        return 0;
    const long walkable = n - m->tiles[PIRR_TILE_WATER];
    if (m->n_components < 1 || m->n_components > walkable)
        return 0;
    /* One walkable component must cover at least 1% of the window, else the
     * spawn neighbourhood is a puddle. */
    if (m->largest_component < n / 100 || m->largest_component > walkable)
        return 0;
    return 1;
}
