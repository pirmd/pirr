#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pirr.h"

#define N_TILES (PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES)

/* World ready to read: init + window loaded at the origin. */
static void
init_world(pirr_world_t *w, uint64_t seed, pirr_world_buffers_t *buf) {
    pirr_world_init(w, seed, buf);
    pirr_world_sync(w, 0, 0, 0);
}

/* Distribution oracle over the spawn-window metrics of seeds 1..64
 * (mode record). Float columns compare within SURVEY_TOL, count columns
 * exactly; center_in_largest is a rate over the seeds (float).
 * Re-record with `test_core_metrics record` on an intentional worldgen
 * change, paste the printed table, review the diff. Pattern after rlk
 * test_tilemap_gen.c SURVEY_Q. */
#define SURVEY_SEEDS 64
#define SURVEY_TOL   1e-3
enum { SURVEY_NCOLS = 13 };   /* per-window metric columns + cil rate */
typedef struct { float q[5]; } quant_t;   /* min p5 med p95 max */

static const char *const SURVEY_NAME[SURVEY_NCOLS] = {
    "water_frac", "land_frac", "entropy", "edge_frac", "pair_entropy",
    "n_patches", "speckle_tiles", "moran_alt", "moran_hum", "moran_tmp",
    "moran_fert", "n_comp", "largest",
};
static const int SURVEY_IS_INT[SURVEY_NCOLS] = {
    0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 1,
};

static const quant_t SURVEY_Q[SURVEY_NCOLS] = {
    /* water_frac */
    { 0.145725f, 0.175456f, 0.230252f, 0.310438f, 0.353733f },
    /* land_frac */
    { 0.646267f, 0.689562f, 0.765191f, 0.824544f, 0.854275f },
    /* entropy */
    { 1.780876f, 1.851167f, 1.920967f, 1.987163f, 2.027709f },
    /* edge_frac */
    { 0.155592f, 0.164912f, 0.180482f, 0.195450f, 0.206250f },
    /* pair_entropy */
    { 2.561397f, 2.632236f, 2.755110f, 2.869185f, 2.912908f },
    /* n_patches */
    { 238.000000f, 260.000000f, 292.000000f, 336.000000f, 340.000000f },
    /* speckle_tiles */
    { 410.000000f, 449.000000f, 514.000000f, 613.000000f, 652.000000f },
    /* moran_alt */
    { 0.959896f, 0.962655f, 0.969988f, 0.974852f, 0.980510f },
    /* moran_hum */
    { 0.931442f, 0.942223f, 0.949195f, 0.955031f, 0.957832f },
    /* moran_tmp */
    { 0.954077f, 0.954722f, 0.959063f, 0.962302f, 0.963802f },
    /* moran_fert */
    { 0.934414f, 0.941205f, 0.951065f, 0.959255f, 0.961853f },
    /* n_comp */
    { 2.000000f, 3.000000f, 7.000000f, 15.000000f, 17.000000f },
    /* largest */
    { 4547.000000f, 5791.000000f, 6977.000000f, 7573.000000f, 7872.000000f },
};
static const float SURVEY_CIL = 0.968750f;   /* center_in_largest rate */

static int
cmp_flt(const void *pa, const void *pb) {
    const float a = *(const float *)pa, b = *(const float *)pb;
    return a < b ? -1 : a > b ? 1 : 0;
}

/* Fills q[c] with the quantiles of column c over seeds 1..nseeds (spawn
 * window) and cil with the center_in_largest rate. Same order statistics
 * as the fuzz survey: p5 = int(0.05*m)+1, med = int((m+1)/2),
 * p95 = int(0.95*m)+1 (1-based). */
static void
survey_compute(int nseeds, quant_t *q, float *cil) {
    static pirr_world_buffers_t buf;
    static pirr_metrics_scratch_t scr;
    static float v[SURVEY_NCOLS][SURVEY_SEEDS];
    int cil_n = 0;
    for (int s = 1; s <= nseeds; s++) {
        pirr_world_t w;
        init_world(&w, (uint64_t)s, &buf);
        int sx, sy;
        assert(pirr_world_spawn(&w, &sx, &sy) == 1);
        pirr_world_sync(&w, sx, sy, 0);
        pirr_metrics_t m;
        pirr_world_metrics(&w, &m, &scr);
        const float col[SURVEY_NCOLS] = {
            m.water_frac, m.land_frac, m.entropy, m.edge_frac,
            m.pair_entropy, (float)m.n_patches, (float)m.speckle_tiles,
            m.altitude.moran, m.humidity.moran,
            m.temperature.moran, m.fertility.moran,
            (float)m.n_components, (float)m.largest_component,
        };
        for (int c = 0; c < SURVEY_NCOLS; c++)
            v[c][s - 1] = col[c];
        const int pi = rlk_tilemap_index(&w.tm, sx, sy);
        assert(pi >= 0);
        if (scr.labels[pi] == m.largest_label)
            cil_n++;
    }
    for (int c = 0; c < SURVEY_NCOLS; c++) {
        qsort(v[c], (size_t)nseeds, sizeof **v, cmp_flt);
        const int mm = nseeds;
        const int p5 = (int)(0.05 * mm) + 1;
        const int med = (int)(((double)mm + 1.0) / 2.0);
        const int p95 = (int)(0.95 * mm) + 1;
        q[c].q[0] = v[c][0];
        q[c].q[1] = v[c][p5 - 1];
        q[c].q[2] = v[c][med - 1];
        q[c].q[3] = v[c][p95 - 1];
        q[c].q[4] = v[c][mm - 1];
    }
    /* cil rate quantiles are degenerate (the rate is one number); store
     * the rate in every slot like rlk's hamming, compared as one float */
    const float rate = (float)cil_n / (float)nseeds;
    *cil = rate;
}

static void
survey_print(const quant_t *q, float cil) {
    printf("static const quant_t SURVEY_Q[SURVEY_NCOLS] = {\n");
    for (int c = 0; c < SURVEY_NCOLS; c++)
        printf("    /* %s */\n    { %.6ff, %.6ff, %.6ff, %.6ff, %.6ff },\n",
               SURVEY_NAME[c],
               (double)q[c].q[0], (double)q[c].q[1], (double)q[c].q[2],
               (double)q[c].q[3], (double)q[c].q[4]);
    printf("};\n");
    printf("static const float SURVEY_CIL = %.6ff;\n", (double)cil);
}

static void
check_survey(void) {
    quant_t q[SURVEY_NCOLS];
    float cil;
    survey_compute(SURVEY_SEEDS, q, &cil);
    for (int c = 0; c < SURVEY_NCOLS; c++)
        for (int k = 0; k < 5; k++)
            if (SURVEY_IS_INT[c])
                assert((int)q[c].q[k] == (int)SURVEY_Q[c].q[k]);
            else
                assert(fabsf(q[c].q[k] - SURVEY_Q[c].q[k]) <= SURVEY_TOL);
    assert(fabsf(cil - SURVEY_CIL) <= SURVEY_TOL);
    printf("ok: survey quantiles over seeds 1..%d (cil rate %.6f)\n",
           SURVEY_SEEDS, (double)cil);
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

/* Structural invariants over the spawn window of seeds 1..64. The observed
 * distribution ranges (entropy, water_frac, moran, components, largest)
 * are gated by the survey table below (SURVEY_Q), not here. */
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
        /* spawn usually lands in the largest walkable component; a few
         * coastal spawns on a small island do not (a rate, not a hard
         * gate -- the window may cut a path around water) */
        const int pi = rlk_tilemap_index(&w.tm, sx, sy);
        assert(pi >= 0);
        if (scr.labels[pi] == m.largest_label)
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

/* "3 ambiances over a few km": from the spawn, walk the window east by one
 * window width, 4 times (~384 tiles); the union of tile types covering at
 * least 10% of any visited window must hold at least 3 distinct types.
 * Calibrated on seeds 1..64: the union always holds 4. */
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
 * (generator-contract violations only: field domains, walkable
 * connectivity). Distribution choices are not gated per window. */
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
main(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "record") == 0) {
        /* print the oracle tables to paste (make test never writes them) */
        quant_t q[SURVEY_NCOLS];
        float cil;
        survey_compute(SURVEY_SEEDS, q, &cil);
        survey_print(q, cil);
        return 0;
    }
    test_metrics_deterministic();
    test_metrics_sane_ranges();
    test_metrics_three_ambiances();
    test_metrics_plausible_gate();
    check_survey();
    return 0;
}
