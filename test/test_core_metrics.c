#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pirr.h"

#define N_TILES (PIRR_WINDOW_W * PIRR_WINDOW_H)

/* Same seed -> identical metrics (field-wise: bit-identical floats). */
static void
test_metrics_deterministic(void) {
    static rlk_tile_t t1[N_TILES], t2[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v2[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP], sb2[PIRR_SUM_CAP];
    static pirr_metrics_scratch_t s1, s2;
    pirr_world_t a, b;
    pirr_world_init(&a, 42, t1, v1, sb1);
    pirr_world_init(&b, 42, t2, v2, sb2);
    pirr_metrics_t m1, m2;
    pirr_world_metrics(&a, &m1, &s1);
    pirr_world_metrics(&b, &m2, &s2);
    assert(memcmp(m1.tiles, m2.tiles, sizeof(m1.tiles)) == 0);
    assert(m1.water_frac == m2.water_frac);
    assert(m1.land_frac == m2.land_frac);
    assert(m1.entropy == m2.entropy);
    assert(m1.edge_frac == m2.edge_frac);
    assert(m1.pair_entropy == m2.pair_entropy);
    assert(m1.n_patches == m2.n_patches);
    assert(m1.speckle_tiles == m2.speckle_tiles);
    assert(m1.n_components == m2.n_components);
    assert(m1.largest_component == m2.largest_component);
    const rlk_stats_field_t *fa[4] = { &m1.alt, &m1.hum, &m1.temp,
                                       &m1.fert };
    const rlk_stats_field_t *fb[4] = { &m2.alt, &m2.hum, &m2.temp,
                                       &m2.fert };
    for (int f = 0; f < 4; f++) {
        assert(fa[f]->min == fb[f]->min);
        assert(fa[f]->max == fb[f]->max);
        assert(fa[f]->mean == fb[f]->mean);
        assert(fa[f]->moran == fb[f]->moran);
    }
}

/* Structural invariants over the spawn window of seeds 1..64. Observed
 * there: entropy [1.78,2.03], water_frac [0.15,0.35], moran [0.93,0.98],
 * components [2,17], largest [4547,7872]; not asserted here -- the
 * distribution gate is the quantiles section of test/fuzz/credibility.json. */
static void
test_metrics_sane_ranges(void) {
    static rlk_tile_t tb[N_TILES];
    static pirr_tile_vals_t vb[N_TILES];
    static pirr_chunk_rec_t sb[PIRR_SUM_CAP];
    static pirr_metrics_scratch_t scr;
    int spawn_in_largest = 0;
    for (uint64_t s = 1; s <= 64; s++) {
        pirr_world_t w;
        pirr_world_init(&w, s, tb, vb, sb);
        int sx, sy;
        assert(pirr_world_spawn(&w, &sx, &sy) == 1);
        pirr_world_sync(&w, sx, sy, 0);
        pirr_metrics_t m;
        pirr_world_metrics(&w, &m, &scr);
        assert(pirr_metrics_plausible(&w, &m) == 1);
        /* spawn usually lands in the largest walkable component; a few
         * coastal spawns on a small island do not (a rate, not a hard
         * gate -- the window may cut a path around water) */
        const int pi = rlk_tilemap_index(&w.tm, sx, sy);
        assert(pi >= 0);
        if (scr.labels[pi] == m.largest_label)
            spawn_in_largest++;

        long total = 0;
        for (int t = 0; t < PIRR_TILE_COUNT; t++)
            total += m.tiles[t];
        assert(total == N_TILES);
        assert(m.water_frac > 0.0f && m.water_frac < 0.75f);
        assert(fabsf(m.land_frac + m.water_frac - 1.0f) < 1e-6f);
        assert(m.entropy > 0.0f
               && m.entropy <= log2f((float)PIRR_TILE_COUNT) + 1e-6f);
        assert(m.edge_frac > 0.0f && m.edge_frac < 1.0f);
        assert(m.pair_entropy >= 0.0f
               && m.pair_entropy
                      <= 2.0f * log2f((float)PIRR_TILE_COUNT) + 1e-6f);
        assert(m.n_patches >= 1 && m.n_patches <= N_TILES);
        assert(m.speckle_tiles >= 0 && m.speckle_tiles <= N_TILES);
        assert(m.n_components >= 1);
        long walkable = N_TILES - m.tiles[PIRR_TILE_WATER];
        assert(m.n_components <= walkable);
        assert(m.largest_component >= 1 && m.largest_component <= walkable);

        const rlk_stats_field_t *fs[4] = { &m.alt, &m.hum, &m.temp,
                                           &m.fert };
        for (int f = 0; f < 4; f++) {
            assert(fs[f]->min <= fs[f]->mean && fs[f]->mean <= fs[f]->max);
            assert(fs[f]->moran >= -1.01f && fs[f]->moran <= 1.01f);
        }
        /* documented value ranges: altitude in m, 0..1 fields in [0,1]
         * (cover == humidity, not measured) */
        assert(m.alt.min >= 0.0f && m.alt.max <= PIRR_ALT_SCALE_M + 1e-3f);
        assert(m.hum.min >= 0.0f && m.hum.max <= 1.0f);
        assert(m.fert.min >= 0.0f && m.fert.max <= 1.0f);
    }
    /* calibrated on seeds 1..64: 62/64 spawns in the largest component */
    assert(spawn_in_largest >= 60);
}

/* "3 ambiances over a few km": from the spawn, walk the window east by one
 * window width, 4 times (~384 tiles); the union of tile types covering at
 * least 10% of any visited window must hold at least 3 distinct types.
 * Calibrated on seeds 1..64: the union always holds 4. */
static void
test_metrics_three_ambiances(void) {
    static rlk_tile_t tb[N_TILES];
    static pirr_tile_vals_t vb[N_TILES];
    static pirr_chunk_rec_t sb[PIRR_SUM_CAP];
    static pirr_metrics_scratch_t scr;
    for (uint64_t s = 1; s <= 64; s++) {
        pirr_world_t w;
        pirr_world_init(&w, s, tb, vb, sb);
        int sx, sy;
        assert(pirr_world_spawn(&w, &sx, &sy) == 1);
        int seen[PIRR_TILE_COUNT] = { 0 };
        for (int k = 0; k < 4; k++) {
            pirr_world_sync(&w, sx + k * PIRR_WINDOW_W, sy, 0);
            pirr_metrics_t m;
            pirr_world_metrics(&w, &m, &scr);
            for (int t = 0; t < PIRR_TILE_COUNT; t++)
                if ((float)m.tiles[t] / (float)N_TILES >= 0.10f)
                    seen[t] = 1;
        }
        int amb = 0;
        for (int t = 0; t < PIRR_TILE_COUNT; t++)
            amb += seen[t];
        assert(amb >= 3);
    }
}

/* The hard gate accepts a normal window and rejects tampered metrics
 * (generator-contract violations only: field domains, walkable
 * connectivity). Distribution choices are not gated per window. */
static void
test_metrics_plausible_gate(void) {
    static rlk_tile_t tb[N_TILES];
    static pirr_tile_vals_t vb[N_TILES];
    static pirr_chunk_rec_t sb[PIRR_SUM_CAP];
    static pirr_metrics_scratch_t scr;
    pirr_world_t w;
    pirr_world_init(&w, 1, tb, vb, sb);
    pirr_metrics_t m;
    pirr_world_metrics(&w, &m, &scr);
    assert(pirr_metrics_plausible(&w, &m) == 1);
    const pirr_metrics_t m0 = m;    /* pristine copy, restored per case */

    m = m0;
    m.alt.min = -1.0f;              /* altitude outside [0, 1200] m */
    assert(pirr_metrics_plausible(&w, &m) == 0);
    m = m0;
    m.hum.max = 2.0f;               /* 0..1 field outside [0,1] */
    assert(pirr_metrics_plausible(&w, &m) == 0);
    m = m0;
    m.hum.min = NAN;                /* NaN fails !(x >= lo) */
    assert(pirr_metrics_plausible(&w, &m) == 0);
    m = m0;
    m.n_components = 0;
    assert(pirr_metrics_plausible(&w, &m) == 0);
    m = m0;
    m.largest_component = 1;        /* below the 1% component floor */
    assert(pirr_metrics_plausible(&w, &m) == 0);

    /* distribution choices are legitimate windows: not gated */
    m = m0;
    m.water_frac = 0.0f;
    m.land_frac = 1.0f;
    m.entropy = 0.0f;
    m.alt.moran = -2.0f;
    assert(pirr_metrics_plausible(&w, &m) == 1);
}

int
main(void) {
    test_metrics_deterministic();
    test_metrics_sane_ranges();
    test_metrics_three_ambiances();
    test_metrics_plausible_gate();
    return 0;
}
