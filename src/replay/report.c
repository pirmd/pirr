#include <inttypes.h>
#include <stdio.h>

#include "replay.h"

void
pirr_replay_report_json(const pirr_report_t *rep, FILE *out) {
    const pirr_metrics_t *met = rep->met;
    fprintf(out, "{\n  \"format\": \"pirr-report v5\",\n");
    fprintf(out, "  \"seed\": %" PRIu64 ",\n", rep->seed);
    fprintf(out, "  \"steps\": %ld,\n", rep->steps);
    fprintf(out, "  \"hash\": \"%016" PRIx64 "\",\n", rep->hash);
    fprintf(out, "  \"checkpoints\": [\n");
    for (int i = 0; i < rep->n_cp; i++)
        fprintf(out, "    {\"step\": %ld, \"hash\": \"%016" PRIx64 "\"}%s\n",
                rep->cp_step[i], rep->cp_hash[i], i + 1 < rep->n_cp ? "," : "");
    fprintf(out, "  ],\n");
    fprintf(out, "  \"invariants\": {\"entities_inside_window\": %s},\n",
            rep->invariant_ok ? "true" : "false");
    fprintf(out, "  \"credibility_ok\": %s,\n",
            rep->cred_ok ? "true" : "false");
    fprintf(out, "  \"world\": {\"w\": %d, \"h\": %d},\n",
            rep->sim->world.tm.w, rep->sim->world.tm.h);
    fprintf(out, "  \"metrics\": {\n");
    fprintf(out, "    \"tiles\": {");
    for (pirr_tile_kind_t t = 0; t < PIRR_TILE_COUNT; t++)
        fprintf(out, "%s\"%s\": %d", t ? ", " : "", pirr_tile_kind_name(t),
                met->tile_counts[t]);
    fprintf(out, "},\n");
    fprintf(out, "    \"water_frac\": %.6f, \"land_frac\": %.6f,\n",
            met->water_frac, met->land_frac);
    fprintf(out, "    \"entropy\": %.6f, \"edge_frac\": %.6f,"
               " \"pair_entropy\": %.6f,\n",
            met->entropy, met->edge_frac, met->pair_entropy);
    fprintf(out, "    \"n_patches\": %d, \"speckle_tiles\": %d,\n",
            met->n_patches, met->speckle_tiles);
    fprintf(out, "    \"moran\": {\"altitude\": %.6f, \"humidity\": %.6f,"
               " \"temperature\": %.6f, \"fertility\": %.6f},\n",
            met->altitude.moran, met->humidity.moran,
            met->temperature.moran, met->fertility.moran);
    fprintf(out, "    \"fields\": {\n");
    const struct { const char *name;
                   const rlk_stats_field_t *fs; } fld[4] = {
        { "altitude", &met->altitude }, { "humidity", &met->humidity },
        { "temperature", &met->temperature }, { "fertility", &met->fertility }
    };
    for (int k = 0; k < 4; k++)
        fprintf(out, "      \"%s\": {\"min\": %.6f, \"max\": %.6f,"
                   " \"mean\": %.6f}%s\n",
                fld[k].name, fld[k].fs->min, fld[k].fs->max,
                fld[k].fs->mean, k + 1 < 4 ? "," : "");
    fprintf(out, "    },\n");
    fprintf(out, "    \"walkable\": {\"n_components\": %d,"
               " \"largest_component\": %d, \"largest_label\": %d,"
               " \"player_in_largest\": %s}\n",
            met->n_components, met->largest_component, met->largest_label,
            rep->in_largest ? "true" : "false");
    fprintf(out, "  }\n}\n");
}
