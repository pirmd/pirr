#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pirr.h"

#define N_TILES (PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES)

/* World ready to read: init + window loaded at the origin. */
static void
init_world(pirr_world_t *w, uint64_t seed, pirr_world_buffers_t *buf) {
    pirr_world_init(w, seed, buf);
    pirr_world_sync(w, 0, 0, 0);
}

/* Same seed -> identical metrics (field-wise: bit-identical floats). */
static void
test_metrics_deterministic(void) {
    static pirr_world_buffers_t b1, b2;
    static pirr_metrics_scratch_t s1, s2;
    pirr_world_t a, b;
    init_world(&a, 42, &b1);
    init_world(&b, 42, &b2);
    pirr_metrics_t m1, m2;
    pirr_world_metrics(&a, &m1, &s1);
    pirr_world_metrics(&b, &m2, &s2);
    assert(memcmp(m1.tile_counts, m2.tile_counts,
                  sizeof(m1.tile_counts)) == 0);
    assert(m1.water_frac == m2.water_frac);
    assert(m1.land_frac == m2.land_frac);
    assert(m1.entropy == m2.entropy);
    assert(m1.edge_frac == m2.edge_frac);
    assert(m1.pair_entropy == m2.pair_entropy);
    assert(m1.n_patches == m2.n_patches);
    assert(m1.speckle_tiles == m2.speckle_tiles);
    assert(m1.n_components == m2.n_components);
    assert(m1.largest_component == m2.largest_component);
    const rlk_stats_field_t *fa[4] = { &m1.altitude, &m1.humidity,
                                      &m1.temperature, &m1.fertility };
    const rlk_stats_field_t *fb[4] = { &m2.altitude, &m2.humidity,
                                      &m2.temperature, &m2.fertility };
    for (int f = 0; f < 4; f++) {
        assert(fa[f]->min == fb[f]->min);
        assert(fa[f]->max == fb[f]->max);
        assert(fa[f]->mean == fb[f]->mean);
        assert(fa[f]->moran == fb[f]->moran);
    }
}

/* Structural invariants over the spawn window of seeds 1..64; the
 * observed distribution ranges are gated by the survey table, not
 * here. */
static void
test_metrics_sane_ranges(void) {
    static pirr_world_buffers_t buf;
    static pirr_metrics_scratch_t scr;
    int spawn_in_largest = 0;
    for (uint64_t s = 1; s <= 64; s++) {
        pirr_world_t w;
        init_world(&w, s, &buf);
        int sx, sy;
        assert(pirr_world_spawn(&w, &sx, &sy) == 1);
        pirr_world_sync(&w, sx, sy, 0);
        pirr_metrics_t m;
        pirr_world_metrics(&w, &m, &scr);
        assert(pirr_metrics_plausible(&m) == 1);
        /* a rate, not a hard gate: coastal spawns may miss the largest
         * component (the window can cut a path around water) */
        if (pirr_metrics_in_largest(&w, &m, &scr, sx, sy))
            spawn_in_largest++;

        int total = 0;
        for (int t = 0; t < PIRR_TILE_COUNT; t++)
            total += m.tile_counts[t];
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
        int walkable = N_TILES - m.tile_counts[PIRR_TILE_WATER];
        assert(m.n_components <= walkable);
        assert(m.largest_component >= 1 && m.largest_component <= walkable);

        const rlk_stats_field_t *fs[4] = { &m.altitude, &m.humidity,
                                           &m.temperature, &m.fertility };
        for (int f = 0; f < 4; f++) {
            assert(fs[f]->min <= fs[f]->mean && fs[f]->mean <= fs[f]->max);
            assert(fs[f]->moran >= -1.01f && fs[f]->moran <= 1.01f);
        }
        /* documented value ranges: altitude in m, 0..1 fields in [0,1]
         * (cover == humidity, not measured) */
        assert(m.altitude.min >= 0.0f
               && m.altitude.max <= PIRR_ALT_SCALE_M + 1e-3f);
        assert(m.humidity.min >= 0.0f && m.humidity.max <= 1.0f);
        assert(m.fertility.min >= 0.0f && m.fertility.max <= 1.0f);
    }
    /* calibrated on seeds 1..64: 62/64 spawns in the largest component */
    assert(spawn_in_largest >= 60);
}

/* "3 ambiances over a few km": the union of tile types covering at
 * least 10% of any visited window (walk east 4 windows from the spawn)
 * must hold at least 3 distinct types. */
static void
test_metrics_three_ambiances(void) {
    static pirr_world_buffers_t buf;
    static pirr_metrics_scratch_t scr;
    for (uint64_t s = 1; s <= 64; s++) {
        pirr_world_t w;
        init_world(&w, s, &buf);
        int sx, sy;
        assert(pirr_world_spawn(&w, &sx, &sy) == 1);
        int seen[PIRR_TILE_COUNT] = { 0 };
        for (int k = 0; k < 4; k++) {
            pirr_world_sync(&w, sx + k * PIRR_WINDOW_NTILES, sy, 0);
            pirr_metrics_t m;
            pirr_world_metrics(&w, &m, &scr);
            for (int t = 0; t < PIRR_TILE_COUNT; t++)
                if ((float)m.tile_counts[t] / (float)N_TILES >= 0.10f)
                    seen[t] = 1;
        }
        int amb = 0;
        for (int t = 0; t < PIRR_TILE_COUNT; t++)
            amb += seen[t];
        assert(amb >= 3);
    }
}

/* The hard gate accepts a normal window and rejects tampered metrics
 * (generator-contract violations only); distribution choices are not
 * gated per window. */
static void
test_metrics_plausible_gate(void) {
    static pirr_world_buffers_t buf;
    static pirr_metrics_scratch_t scr;
    pirr_world_t w;
    init_world(&w, 1, &buf);
    pirr_metrics_t m;
    pirr_world_metrics(&w, &m, &scr);
    assert(pirr_metrics_plausible(&m) == 1);
    const pirr_metrics_t m0 = m;    /* pristine copy, restored per case */

    m = m0;
    m.altitude.min = -1.0f;         /* altitude outside [0, 1200] m */
    assert(pirr_metrics_plausible(&m) == 0);
    m = m0;
    m.humidity.max = 2.0f;          /* 0..1 field outside [0,1] */
    assert(pirr_metrics_plausible(&m) == 0);
    m = m0;
    m.humidity.min = NAN;           /* NaN fails !(x >= lo) */
    assert(pirr_metrics_plausible(&m) == 0);
    m = m0;
    m.n_components = 0;
    assert(pirr_metrics_plausible(&m) == 0);
    m = m0;
    m.largest_component = 1;        /* below the 1% component floor */
    assert(pirr_metrics_plausible(&m) == 0);

    /* distribution choices are legitimate windows: not gated */
    m = m0;
    m.water_frac = 0.0f;
    m.land_frac = 1.0f;
    m.entropy = 0.0f;
    m.altitude.moran = -2.0f;
    assert(pirr_metrics_plausible(&m) == 1);
}

int
main(void) {
    test_metrics_deterministic();
    test_metrics_sane_ranges();
    test_metrics_three_ambiances();
    test_metrics_plausible_gate();
    return 0;
}
