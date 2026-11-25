/* headless - deterministic CLI over the pirr core (no rendering).
 *
 * Usage:
 *   headless [-h|--help] [--seed N] [--steps K] [--report-json out.json|-]
 *             [--hash-only] [--load save.bin] [--save save.bin] [journal]
 *
 * The seed comes from --seed, or from a "# seed N" comment line in the
 * journal when --seed is omitted; giving both with different values is a
 * usage error.
 *
 * The journal is the single optional positional argument; if omitted, it is
 * read from stdin. --load restores a save written by --save, right after
 * init (the --seed value must match the saved seed); the journal, if any,
 * is then applied on top. --save writes the final state after the journal.
 * --report-json writes a "pirr-report v3" JSON (state hash, checkpoints,
 * invariants, credibility_ok, world window metrics); "-" writes it to stdout.
 *
 * -h/--help prints the usage on stdout and exits 0; an unknown option or a
 * second positional prints it on stderr and exits 2.
 *
 * Exit codes: 0 ok, 2 usage error, 3 journal error, 4 save/load error.
 * --hash-only prints only the final 16-hex-digit state hash (for scripts).
 */

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pirr.h"

#define MAX_ACTIONS (1 << 20)
#define CHECKPOINT_EVERY 64

static rlk_tile_t       tile_buf[PIRR_WINDOW_W * PIRR_WINDOW_H];
static pirr_tile_vals_t vals_buf[PIRR_WINDOW_W * PIRR_WINDOW_H];
static pirr_chunk_rec_t sum_buf[PIRR_SUM_CAP];
static pirr_metrics_scratch_t met_scr;

static void
usage(const char *prog, FILE *out) {
    fprintf(out,
            "usage: %s [-h|--help] [--seed N] [--steps K] [--report-json out.json]"
            " [--hash-only] [--load in.bin] [--save out.bin] [journal]\n",
            prog);
}

static int
entities_inside_window(const pirr_sim_t *sim) {
    for (int i = 0; i < sim->ents.n; i++) {
        const rlk_entity_t *e = &sim->ents.ents[i];
        if (!rlk_tilemap_get(&sim->world.tm, e->x, e->y))
            return 0;
    }
    return 1;
}

int
main(int argc, char **argv) {
    /* Program name in messages: basename of argv[0]. */
    const char *slash = strrchr(argv[0], '/');
    const char *prog = slash ? slash + 1 : argv[0];

    uint64_t seed = 0;
    uint64_t file_seed = 0;
    int have_file_seed = 0;
    const char *journal_path = NULL;
    const char *report_path = NULL;
    const char *load_path = NULL;
    const char *save_path = NULL;
    long steps = -1;   /* -1 = all */
    int hash_only = 0;
    int have_seed = 0;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            usage(prog, stdout);
            return 0;
        } else if (strcmp(a, "--seed") == 0 && i + 1 < argc) {
            seed = strtoull(argv[++i], NULL, 0);
            have_seed = 1;
        } else if (strcmp(a, "--steps") == 0 && i + 1 < argc) {
            steps = strtol(argv[++i], NULL, 0);
        } else if (strcmp(a, "--report-json") == 0 && i + 1 < argc) {
            report_path = argv[++i];
        } else if (strcmp(a, "--hash-only") == 0) {
            hash_only = 1;
        } else if (strcmp(a, "--load") == 0 && i + 1 < argc) {
            load_path = argv[++i];
        } else if (strcmp(a, "--save") == 0 && i + 1 < argc) {
            save_path = argv[++i];
        } else if (a[0] == '-' && a[1] != '\0') {
            usage(prog, stderr);    /* unknown option */
            return 2;
        } else if (journal_path) {  /* more than one positional */
            usage(prog, stderr);
            return 2;
        } else {
            journal_path = a;       /* positional: journal file */
        }
    }
    const char *jname = journal_path ? journal_path : "<stdin>";
    FILE *f = journal_path ? fopen(journal_path, "r") : stdin;
    if (!f) {
        fprintf(stderr, "%s: cannot open journal %s\n", prog, jname);
        return 3;
    }

    char line[256];
    if (!fgets(line, sizeof(line), f) || !pirr_action_check_header(line)) {
        fprintf(stderr, "%s: %s: missing \"%s\" header\n",
                prog, jname, PIRR_JOURNAL_MAGIC);
        fclose(f);
        return 3;
    }

    static pirr_action_t actions[MAX_ACTIONS];
    long n_actions = 0;
    while (fgets(line, sizeof(line), f)) {
        pirr_action_t a;
        int r = pirr_action_parse(line, &a);
        if (r < 0) {
            fprintf(stderr, "%s: %s: malformed line: %s", prog, jname, line);
            fclose(f);
            return 3;
        }
        if (r == 1) {
            if (n_actions >= MAX_ACTIONS) {
                fprintf(stderr, "%s: journal too large\n", prog);
                fclose(f);
                return 3;
            }
            actions[n_actions++] = a;
        } else if (strncmp(line, "# seed ", 7) == 0) {
            file_seed = strtoull(line + 7, NULL, 0);
            have_file_seed = 1;
        }
    }
    fclose(f);

    if (have_file_seed) {
        if (have_seed && seed != file_seed) {
            fprintf(stderr, "%s: --seed %" PRIu64 " conflicts with journal"
                    " \"# seed %" PRIu64 "\"\n", prog, seed, file_seed);
            return 2;
        }
        seed = file_seed;
        have_seed = 1;
    }
    if (!have_seed) {
        usage(prog, stderr);
        return 2;
    }

    long limit = (steps < 0 || steps > n_actions) ? n_actions : steps;

    pirr_sim_t sim;
    pirr_sim_init(&sim, seed, tile_buf, vals_buf, sum_buf);

    if (load_path) {
        FILE *sf = fopen(load_path, "rb");
        rlk_err_t e = sf ? pirr_sim_load(&sim, sf) : RLK_E_INVALID;
        if (sf)
            fclose(sf);
        if (e != RLK_OK) {
            fprintf(stderr, "%s: cannot load %s (bad file or seed mismatch)\n",
                    prog, load_path);
            return 4;
        }
    }

    static uint64_t cp_hash[MAX_ACTIONS / CHECKPOINT_EVERY + 2];
    static long    cp_step[MAX_ACTIONS / CHECKPOINT_EVERY + 2];
    int n_cp = 0;
    cp_step[n_cp] = 0;
    cp_hash[n_cp] = pirr_sim_hash(&sim);
    n_cp++;

    /* Debug invariant: sum of the applied action costs = clock advance. */
    const uint64_t clock0 = sim.turn;   /* after init or --load */
    uint64_t cost_sum = 0;
    int invariant_ok = 1;
    for (long i = 0; i < limit; i++) {
        pirr_sim_apply(&sim, actions[i]);
        cost_sum += pirr_action_cost(actions[i].kind);
        if (!entities_inside_window(&sim))
            invariant_ok = 0;
        if ((i + 1) % CHECKPOINT_EVERY == 0) {
            cp_step[n_cp] = (long)(i + 1);
            cp_hash[n_cp] = pirr_sim_hash(&sim);
            n_cp++;
        }
    }
    uint64_t hash = pirr_sim_hash(&sim);
    cp_step[n_cp] = limit;
    cp_hash[n_cp] = hash;
    n_cp++;
    const int clock_ok = sim.turn == clock0 + cost_sum;

    if (save_path) {
        FILE *sf = fopen(save_path, "wb");
        rlk_err_t e = sf ? pirr_sim_save(&sim, sf) : RLK_E_INVALID;
        if (sf)
            fclose(sf);
        if (e != RLK_OK) {
            fprintf(stderr, "%s: cannot write save %s\n", prog, save_path);
            return 4;
        }
    }

    static const char *type_name[PIRR_TILE_COUNT] =
        { "water", "sand", "grass", "forest", "rock" };

    if (hash_only) {
        printf("%016" PRIx64 "\n", hash);
        return 0;
    }

    if (report_path) {
        FILE *o = strcmp(report_path, "-") == 0 ? stdout : fopen(report_path, "w");
        if (!o) {
            fprintf(stderr, "%s: cannot write report %s\n", prog, report_path);
            return 2;
        }
        /* Window metrics, computed only on request (the fuzz path never
         * asks for a report). */
        pirr_metrics_t met;
        pirr_world_metrics(&sim.world, &met, &met_scr);
        int cred_ok = pirr_metrics_plausible(&sim.world, &met);
        fprintf(o, "{\n  \"format\": \"pirr-report v3\",\n");
        fprintf(o, "  \"seed\": %" PRIu64 ",\n", seed);
        fprintf(o, "  \"steps\": %ld,\n", limit);
        fprintf(o, "  \"hash\": \"%016" PRIx64 "\",\n", hash);
        fprintf(o, "  \"checkpoints\": [\n");
        for (int i = 0; i < n_cp; i++)
            fprintf(o, "    {\"step\": %ld, \"hash\": \"%016" PRIx64 "\"}%s\n",
                    cp_step[i], cp_hash[i], i + 1 < n_cp ? "," : "");
        fprintf(o, "  ],\n");
        fprintf(o, "  \"invariants\": {\"entities_inside_window\": %s},\n",
                invariant_ok ? "true" : "false");
        fprintf(o, "  \"credibility_ok\": %s,\n", cred_ok ? "true" : "false");
        fprintf(o, "  \"world\": {\"w\": %d, \"h\": %d},\n",
                sim.world.tm.w, sim.world.tm.h);
        fprintf(o, "  \"metrics\": {\n");
        fprintf(o, "    \"tiles\": {");
        for (int t = 0; t < PIRR_TILE_COUNT; t++)
            fprintf(o, "%s\"%s\": %ld", t ? ", " : "", type_name[t], met.tiles[t]);
        fprintf(o, "},\n");
        fprintf(o, "    \"water_frac\": %.6f, \"land_frac\": %.6f,\n",
                met.water_frac, met.land_frac);
        fprintf(o, "    \"entropy\": %.6f, \"edge_frac\": %.6f,"
                   " \"pair_entropy\": %.6f,\n",
                met.raster.entropy, met.raster.edge_frac,
                met.raster.pair_entropy);
        fprintf(o, "    \"n_patches\": %d, \"lzss_bits\": %ld,"
                   " \"compress_ratio\": %.6f,\n",
                met.raster.n_patches, met.raster.lzss_bits,
                met.raster.compress_ratio);
        fprintf(o, "    \"moran\": {\"altitude\": %.6f, \"humidity\": %.6f,"
                   " \"temperature\": %.6f, \"fertility\": %.6f,"
                   " \"cover\": %.6f},\n",
                met.alt.moran, met.hum.moran, met.temp.moran,
                met.fert.moran, met.cover.moran);
        fprintf(o, "    \"fields\": {\n");
        const struct { const char *name; const pirr_field_stats_t *fs; } fld[5] = {
            { "altitude", &met.alt }, { "humidity", &met.hum },
            { "temperature", &met.temp }, { "fertility", &met.fert },
            { "cover", &met.cover }
        };
        for (int k = 0; k < 5; k++)
            fprintf(o, "      \"%s\": {\"min\": %.6f, \"max\": %.6f,"
                       " \"mean\": %.6f}%s\n",
                    fld[k].name, fld[k].fs->min, fld[k].fs->max,
                    fld[k].fs->mean, k + 1 < 5 ? "," : "");
        fprintf(o, "    },\n");
        fprintf(o, "    \"walkable\": {\"n_components\": %d,"
                   " \"largest_component\": %d}\n",
                met.n_components, met.largest_component);
        fprintf(o, "  }\n}\n");
        if (o != stdout)
            fclose(o);
    }

    /* Plain summary on stdout, unless the report already went there. */
    if (!report_path || strcmp(report_path, "-") != 0) {
        /* world summary: tile type counts over the loaded window */
        long counts[PIRR_TILE_COUNT] = {0};
        for (int i = 0; i < sim.world.tm.w * sim.world.tm.h; i++)
            counts[sim.world.tm.tiles[i].type]++;
        printf("seed %" PRIu64 "\n", seed);
        printf("steps %ld\n", limit);
        printf("hash %016" PRIx64 "\n", hash);
        for (int t = 0; t < PIRR_TILE_COUNT; t++)
            printf("%s %ld\n", type_name[t], counts[t]);
        printf("invariants entities_inside_window %s\n",
               invariant_ok ? "ok" : "VIOLATED");
        printf("invariants clock_cost_sum %s\n",
               clock_ok ? "ok" : "VIOLATED");
    }
    return 0;
}
