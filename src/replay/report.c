/* Byte-stable run report over a replayed run: the "pirr-report v5" JSON
 * (pirr-cli --report-json, embedded per-seed in the fuzz credibility
 * report). The per-window worldgen survey lives in fuzz/ (fuzz_pirr
 * credibility) since pirr-cli dropped --report-csv. "-" paths are handled
 * by the callers; these writers take an open FILE*. */

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "replay.h"

/* Single tile-name helper shared with the pirr-cli summary. */
const char *
pirr_replay_tile_name(uint8_t t) {
    const char *n = pirr_tile_name(t);
    return n ? n : "?";
}

/* Full run report as "pirr-report v5" JSON: hash, checkpoints, invariants,
 * credibility, window metrics. */
int
pirr_replay_report_json(const pirr_report_t *rep, FILE *o) {
    const pirr_metrics_t *met = rep->met;
    fprintf(o, "{\n  \"format\": \"pirr-report v5\",\n");
    fprintf(o, "  \"seed\": %" PRIu64 ",\n", rep->seed);
    fprintf(o, "  \"steps\": %ld,\n", rep->steps);
    fprintf(o, "  \"hash\": \"%016" PRIx64 "\",\n", rep->hash);
    fprintf(o, "  \"checkpoints\": [\n");
    for (int i = 0; i < rep->n_cp; i++)
        fprintf(o, "    {\"step\": %ld, \"hash\": \"%016" PRIx64 "\"}%s\n",
                rep->cp_step[i], rep->cp_hash[i], i + 1 < rep->n_cp ? "," : "");
    fprintf(o, "  ],\n");
    fprintf(o, "  \"invariants\": {\"entities_inside_window\": %s},\n",
            rep->invariant_ok ? "true" : "false");
    fprintf(o, "  \"credibility_ok\": %s,\n", rep->cred_ok ? "true" : "false");
    fprintf(o, "  \"world\": {\"w\": %d, \"h\": %d},\n",
            rep->sim->world.tm.w, rep->sim->world.tm.h);
    fprintf(o, "  \"metrics\": {\n");
    fprintf(o, "    \"tiles\": {");
    for (int t = 0; t < PIRR_TILE_COUNT; t++)
        fprintf(o, "%s\"%s\": %ld", t ? ", " : "", pirr_replay_tile_name((uint8_t)t),
                met->tiles[t]);
    fprintf(o, "},\n");
    fprintf(o, "    \"water_frac\": %.6f, \"land_frac\": %.6f,\n",
            met->water_frac, met->land_frac);
    fprintf(o, "    \"entropy\": %.6f, \"edge_frac\": %.6f,"
               " \"pair_entropy\": %.6f,\n",
            met->entropy, met->edge_frac, met->pair_entropy);
    fprintf(o, "    \"n_patches\": %d, \"speckle_tiles\": %d,\n",
            met->n_patches, met->speckle_tiles);
    fprintf(o, "    \"moran\": {\"altitude\": %.6f, \"humidity\": %.6f,"
               " \"temperature\": %.6f, \"fertility\": %.6f},\n",
            met->alt.moran, met->hum.moran, met->temp.moran, met->fert.moran);
    fprintf(o, "    \"fields\": {\n");
    const struct { const char *name;
                   const rlk_stats_field_t *fs; } fld[4] = {
        { "altitude", &met->alt }, { "humidity", &met->hum },
        { "temperature", &met->temp }, { "fertility", &met->fert }
    };
    for (int k = 0; k < 4; k++)
        fprintf(o, "      \"%s\": {\"min\": %.6f, \"max\": %.6f,"
                   " \"mean\": %.6f}%s\n",
                fld[k].name, fld[k].fs->min, fld[k].fs->max,
                fld[k].fs->mean, k + 1 < 4 ? "," : "");
    fprintf(o, "    },\n");
    fprintf(o, "    \"walkable\": {\"n_components\": %d,"
               " \"largest_component\": %d, \"largest_label\": %d,"
               " \"player_in_largest\": %s}\n",
            met->n_components, met->largest_component, met->largest_label,
            rep->in_largest ? "true" : "false");
    fprintf(o, "  }\n}\n");
    return 0;
}
