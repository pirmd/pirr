/* Byte-stable run reports over a replayed run: the "pirr-report v5" JSON
 * (pirr-cli --report-json, embedded per-seed in the fuzz credibility
 * report) and the per-window worldgen CSV survey (fuzz_pirr credibility).
 * Shared by pirr-cli and fuzz_pirr so both binaries emit the same bytes.
 * "-" paths are handled by the callers; these writers take an open FILE*. */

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

/* Per-window worldgen metrics as CSV: one line per surveyed window, a
 * side x side grid around the spawn, PIRR_SURVEY_STRIDE tiles apart. The
 * column order is consumed by the fuzz_pirr credibility quantile survey
 * (fuzz/fuzz.c). */
int
pirr_replay_report_csv(pirr_report_t *rep, FILE *c, int windows) {
    fprintf(c, "seed,win,water_frac,land_frac,entropy,edge_frac,"
               "pair_entropy,n_patches,speckle_tiles,"
               "moran_alt,moran_hum,moran_tmp,moran_fert,"
               "alt_min,alt_max,alt_mean,hum_min,hum_max,hum_mean,"
               "tmp_min,tmp_max,tmp_mean,fert_min,fert_max,fert_mean,"
               "n_comp,largest,center_in_largest\n");
    int sx = 0, sy = 0;
    (void)pirr_world_spawn(&rep->sim->world, &sx, &sy);
    int side = 1;
    while (side * side < windows)
        side++;
    for (int k = 0; k < windows; k++) {
        const int dx = (k % side - side / 2) * PIRR_SURVEY_STRIDE;
        const int dy = (k / side - side / 2) * PIRR_SURVEY_STRIDE;
        pirr_world_sync(&rep->sim->world, sx + dx, sy + dy, 0);
        pirr_world_metrics(&rep->sim->world, rep->met, rep->scr);
        const int ci = rlk_tilemap_index(&rep->sim->world.tm, sx + dx, sy + dy);
        const int cin =
            ci >= 0 && rep->scr->labels[ci] == rep->met->largest_label;
        fprintf(c, "%" PRIu64 ",%d,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%d,"
                   "%.6f,%.6f,%.6f,%.6f,"
                   "%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,"
                   "%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,"
                   "%d,%d,%d\n",
                rep->seed, k, rep->met->water_frac, rep->met->land_frac,
                rep->met->entropy, rep->met->edge_frac, rep->met->pair_entropy,
                rep->met->n_patches, rep->met->speckle_tiles,
                rep->met->alt.moran, rep->met->hum.moran,
                rep->met->temp.moran, rep->met->fert.moran,
                rep->met->alt.min, rep->met->alt.max, rep->met->alt.mean,
                rep->met->hum.min, rep->met->hum.max, rep->met->hum.mean,
                rep->met->temp.min, rep->met->temp.max, rep->met->temp.mean,
                rep->met->fert.min, rep->met->fert.max, rep->met->fert.mean,
                rep->met->n_components, rep->met->largest_component,
                cin ? 1 : 0);
    }
    /* The survey re-centered the world window on each probed tile and
     * overwrote *rep->met: restore the replay-end state (window back on
     * the player, metrics recomputed) so a following json report or the
     * stdout summary describes the replayed state, not the last probe. */
    const pirr_entity_t *pl = &rep->sim->ents.ents[PIRR_PLAYER_ID];
    pirr_world_sync(&rep->sim->world, pl->base.x, pl->base.y, rep->sim->turn);
    pirr_world_metrics(&rep->sim->world, rep->met, rep->scr);
    const int pi = rlk_tilemap_index(&rep->sim->world.tm, pl->base.x, pl->base.y);
    rep->in_largest = pi >= 0 && rep->scr->labels[pi] == rep->met->largest_label;
    return 0;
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
