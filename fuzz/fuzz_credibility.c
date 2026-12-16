/* Credibility oracle batch: worldgen metrics over seeds 1..N with the
 * 3x3 window survey around each spawn. Emits the tracked
 * pirr-fuzz-credibility v6 report byte-for-byte (oracle:
 * golden/credibility.json); --runs adds the exploratory v7 with the
 * full pirr-report v5 embedded per seed in runs[]. */

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fuzz.h"
#include "parse.h"

enum { FZ_NCOL = 26 };   /* survey metric columns, in report order */

/* Survey column names, exactly as the report prints them. */
static const char *const COLNAMES[FZ_NCOL] = {
    "water_frac", "land_frac", "entropy", "edge_frac", "pair_entropy",
    "n_patches", "speckle_tiles",
    "moran_altitude", "moran_humidity", "moran_temperature", "moran_fertility",
    "altitude_min", "altitude_max", "altitude_mean",
    "humidity_min", "humidity_max", "humidity_mean",
    "temperature_min", "temperature_max", "temperature_mean",
    "fertility_min", "fertility_max", "fertility_mean",
    "n_components", "largest_component", "center_in_largest"
};

static int
col_isint(int c) {
    return c == 5 || c == 6 || c == 23 || c == 24;
}

/* One survey row straight from the window metrics (no text round-trip:
 * the report prints %.6f, and %.6f -> parse -> %.6f is a fixpoint, so the
 * in-memory values print byte-identically). */
static void
survey_row(const pirr_metrics_t *met, int cin, double row[FZ_NCOL]) {
    row[0] = met->water_frac;
    row[1] = met->land_frac;
    row[2] = met->entropy;
    row[3] = met->edge_frac;
    row[4] = met->pair_entropy;
    row[5] = met->n_patches;
    row[6] = met->speckle_tiles;
    row[7] = met->altitude.moran;
    row[8] = met->humidity.moran;
    row[9] = met->temperature.moran;
    row[10] = met->fertility.moran;
    row[11] = met->altitude.min;
    row[12] = met->altitude.max;
    row[13] = met->altitude.mean;
    row[14] = met->humidity.min;
    row[15] = met->humidity.max;
    row[16] = met->humidity.mean;
    row[17] = met->temperature.min;
    row[18] = met->temperature.max;
    row[19] = met->temperature.mean;
    row[20] = met->fertility.min;
    row[21] = met->fertility.max;
    row[22] = met->fertility.mean;
    row[23] = met->n_components;
    row[24] = met->largest_component;
    row[25] = cin;
}

static int
cmp_dbl(const void *pa, const void *pb) {
    const double a = *(const double *)pa, b = *(const double *)pb;
    return a < b ? -1 : a > b ? 1 : 0;
}

static int
credibility(long n, int with_runs, FILE *out) {
    if (n < 1)
        return 2;
    const int W = PIRR_FUZZ_WINDOWS;

    long *hv = malloc((size_t)n * sizeof *hv);
    double **vals = calloc(FZ_NCOL, sizeof *vals);
    if (!hv || !vals) {
        free(hv);
        free(vals);
        return 2;
    }
    const long nrow = n * W;   /* rows per column, known upfront */
    for (int c = 0; c < FZ_NCOL; c++)
        if (!(vals[c] = malloc((size_t)nrow * sizeof *vals[c]))) {
            while (c-- > 0)
                free(vals[c]);
            free(vals);
            free(hv);
            return 2;
        }
    long nhv = 0, nr = 0, cin_n = 0;

    fprintf(out, "{\n  \"format\": \"%s\",\n  \"seeds\": %ld,\n"
            "  \"windows\": %d,\n",
            with_runs ? "pirr-fuzz-credibility v7" : "pirr-fuzz-credibility v6",
            n, W);
    if (with_runs)
        fprintf(out, "  \"runs\": [\n");

    for (long i = 1; i <= n; i++) {
        static pirr_world_buffers_t wbuf;
        static pirr_metrics_scratch_t scr;
        pirr_sim_t sim;
        pirr_sim_init(&sim, (uint64_t)i, &wbuf);
        pirr_metrics_t met;
        pirr_world_metrics(&sim.world, &met, &scr);
        static uint64_t cp_h[2];
        static long cp_s[2];
        cp_s[0] = 0;
        cp_h[0] = pirr_sim_hash(&sim);
        cp_s[1] = 0;
        cp_h[1] = cp_h[0];
        pirr_report_t rep = { .sim = &sim, .seed = (uint64_t)i, .steps = 0,
                              .hash = cp_h[0], .cp_hash = cp_h,
                              .cp_step = cp_s, .n_cp = 2,
                              .invariant_ok = 1, .clock_ok = 1, .needs_ok = 1,
                              .needs_mono_ok = 1, .met = &met };
        rep.cred_ok = pirr_metrics_plausible(&met);
        const pirr_entity_t *pl = &sim.ents.ents[PIRR_PLAYER_ID];
        rep.in_largest = pirr_metrics_in_largest(&sim.world, &met, &scr,
                                                 pl->base.x, pl->base.y);

        if (with_runs) {
            if (i > 1)
                fprintf(out, ",\n");
            pirr_replay_report_json(&rep, out);
        }
        if (!rep.cred_ok)
            hv[nhv++] = i;
        /* in-memory survey: W windows on a side x side grid around the
         * spawn */
        int sx = 0, sy = 0;
        (void)pirr_world_spawn(&sim.world, &sx, &sy);
        int side = 1;
        while (side * side < W)
            side++;
        for (int k = 0; k < W; k++) {
            const int dx = (k % side - side / 2) * PIRR_FUZZ_SURVEY_STRIDE;
            const int dy = (k / side - side / 2) * PIRR_FUZZ_SURVEY_STRIDE;
            pirr_world_sync(&sim.world, sx + dx, sy + dy, 0);
            pirr_world_metrics(&sim.world, &met, &scr);
            const int cin = pirr_metrics_in_largest(&sim.world, &met, &scr,
                                                     sx + dx, sy + dy);
            double row[FZ_NCOL];
            survey_row(&met, cin, row);
            for (int c = 0; c < FZ_NCOL; c++)
                vals[c][nr] = row[c];
            nr++;
            cin_n += cin;
        }
    }
    if (with_runs)
        fprintf(out, "  ],\n");
    fprintf(out, "  \"quantiles\": {\n");

    /* quantiles over the in-memory survey, 1-based order statistics:
     * sort each column, p5 = int(0.05*m)+1, med = int((m+1)/2),
     * p95 = int(0.95*m)+1, no libm */
    const long ns = nrow;
    for (int c = 0; c < FZ_NCOL; c++) {
        const long m = ns;
        qsort(vals[c], (size_t)m, sizeof **vals, cmp_dbl);
        const long p5 = (long)(0.05 * (double)m) + 1;
        const long med = (long)(((double)m + 1.0) / 2.0);
        const long p95 = (long)(0.95 * (double)m) + 1;
        if (c == 25)
            fprintf(out, "    \"%s_rate\": %.6f", COLNAMES[c],
                    (double)cin_n / (double)ns);
        else if (col_isint(c))
            fprintf(out, "    \"%s\": {\"min\": %d, \"p5\": %d, \"med\": %d,"
                    " \"p95\": %d, \"max\": %d}", COLNAMES[c],
                    (int)vals[c][0], (int)vals[c][p5 - 1],
                    (int)vals[c][med - 1], (int)vals[c][p95 - 1],
                    (int)vals[c][m - 1]);
        else
            fprintf(out, "    \"%s\": {\"min\": %.6f, \"p5\": %.6f, \"med\":"
                    " %.6f, \"p95\": %.6f, \"max\": %.6f}", COLNAMES[c],
                    vals[c][0], vals[c][p5 - 1], vals[c][med - 1],
                    vals[c][p95 - 1], vals[c][m - 1]);
        if (c < FZ_NCOL - 1)
            fprintf(out, ",");
        fprintf(out, "\n");
    }
    char hvj[8192];
    size_t l = 0;
    hvj[0] = '\0';
    for (long i = 0; i < nhv; i++) {
        if (l + 32 >= sizeof hvj)
            break;   /* entries are short; l must never pass sizeof hvj,
                        else sizeof hvj - l would underflow */
        l += (size_t)snprintf(hvj + l, sizeof hvj - l, "%s{\"seed\": %ld}",
                              i ? ", " : "", hv[i]);
    }
    fprintf(out, "  },\n  \"hard_violations\": [%s]\n}\n", hvj);

    if (nhv) {
        fprintf(stderr, "pirr-fuzz: credibility: credibility_ok=false on"
                " seeds:");
        for (long i = 0; i < nhv; i++)
            fprintf(stderr, " %ld", hv[i]);
        fputc('\n', stderr);
    }
    for (int c = 0; c < FZ_NCOL; c++)
        free(vals[c]);
    free(vals);
    free(hv);
    return nhv ? 1 : 0;
}

static void
usage(const char *prog) {
    fprintf(stderr,
            "usage: %s [N] [--runs] [--ref ORACLE.json]\n"
            "exit:  0 ok, 1 hard violations/--ref drift, 2 usage\n",
            prog);
}

int
main(int argc, char **argv) {
    const char *slash = strrchr(argv[0], '/');
    const char *prog = slash ? slash + 1 : argv[0];
    long n = PIRR_FUZZ_CRED_N;
    int runs = 0;
    const char *ref = NULL;
    int pos = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--runs") == 0)
            runs = 1;
        else if (strcmp(argv[i], "--ref") == 0 && i + 1 < argc)
            ref = argv[++i];
        else if (pos == 0 && pirr_parse_long(argv[i], 1, LONG_MAX, &n) == 0)
            pos = 1;
        else {
            usage(prog);
            return 2;
        }
    }
    FILE *rep = stdout;
    if (ref) {
        rep = tmpfile();
        if (!rep)
            return 2;
    }
    return pirr_fuzz_report(rep, ref, n, credibility(n, runs, rep), stdout);
}
