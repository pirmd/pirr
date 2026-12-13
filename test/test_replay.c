/* test_replay - the replay engine over a log: the engine's final hash
 * must equal a direct sim replay of the same log (one synthetic, plus
 * golden replays when run from test/), dump/map are byte-stable and
 * read-only, conditions scan from step 0, shots are exact P6. */

#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "pirr.h"
#include "replay.h"
#include "shot.h"

static pirr_action_t buf[PIRR_ACTION_LOG_CAP_MAX];

static void
check_log(const pirr_action_log_t *log, uint64_t seed, uint64_t want_final) {
    static pirr_replay_t rp;
    pirr_replay_open(&rp, log, seed);
    while (rp.step < rp.n)
        pirr_replay_step(&rp);
    assert(rp.n == (long)log->n);
    assert(pirr_replay_hash(&rp) == want_final);
    printf("ok: %ld actions, final hash %016" PRIx64 "\n",
           (long)log->n, want_final);
}

int
main(void) {
    /* Synthetic 200-action log over seed 7. */
    pirr_action_log_t log = { .actions = buf, .cap = PIRR_ACTION_LOG_CAP_MAX };
    log.n = 200;
    log.seed = 7;
    for (long i = 0; i < (long)log.n; i++) {
        switch (i % 8) {
        case 0: case 3: case 5:
            buf[i] = (pirr_action_t){ .kind = PIRR_ACT_MOVE, .dx = 1 };
            break;
        case 1:
            buf[i] = (pirr_action_t){ .kind = PIRR_ACT_MOVE, .dy = 1 };
            break;
        case 2:
            buf[i] = PIRR_ACTION_WAIT;
            break;
        case 4:
            buf[i] = PIRR_ACTION_REST;
            break;
        case 6:
            buf[i] = PIRR_ACTION_DRINK;
            break;
        default:
            buf[i] = (pirr_action_t){ .kind = PIRR_ACT_MOVE, .dx = -1 };
            break;
        }
    }
    /* Reference hash: plain forward replay without the replay engine. */
    static pirr_world_buffers_t wbuf;
    static pirr_sim_t sim;
    pirr_sim_init(&sim, 7, &wbuf);
    for (long i = 0; i < (long)log.n; i++)
        pirr_sim_step(&sim, buf[i]);
    check_log(&log, 7, pirr_sim_hash(&sim));

    /* dump/map at step K: byte-stable output, hash line matches, and the
     * out-of-window probes of map must not change the state hash. */
    {
        static pirr_replay_t rp;
        pirr_replay_open(&rp, &log, 7);
        while (rp.step < 128)
            pirr_replay_step(&rp);
        const uint64_t h = pirr_replay_hash(&rp);
        FILE *f = tmpfile();
        assert(f);
        pirr_replay_dump(&rp, f);
        rewind(f);
        char line[256], want_hash[32];
        int saw_hash = 0, saw_step = 0;
        snprintf(want_hash, sizeof want_hash, "hash: %016" PRIx64, h);
        while (fgets(line, sizeof line, f)) {
            if (strncmp(line, want_hash, strlen(want_hash)) == 0)
                saw_hash = 1;
            if (strcmp(line, "step: 128\n") == 0)
                saw_step = 1;
        }
        fclose(f);
        assert(saw_hash && saw_step);
        f = tmpfile();
        assert(f);
        pirr_replay_map(&rp, 2, f);
        rewind(f);
        int rows = 0, at_center = 0;
        assert(fgets(line, sizeof line, f));   /* header line */
        while (fgets(line, sizeof line, f)) {
            if (rows == 2 && line[2] == '@')
                at_center = 1;
            rows++;
        }
        fclose(f);
        assert(rows == 5 && at_center);
        assert(pirr_replay_hash(&rp) == h);   /* map probes are read-only */
    }

    /* Stop conditions: an all-wait log on seed 5 dies of thirst. The
     * manual scan re-derives each predicate from the raw state (not
     * from the engine's own evaluator), so first() is checked against
     * an independent truth. */
    {
        pirr_action_log_t wl = { .actions = buf, .cap = PIRR_ACTION_LOG_CAP_MAX };
        wl.n = 100000;   /* thirst death needs ~2.5 days of 10 s waits */
        wl.seed = 5;
        for (long i = 0; i < (long)wl.n; i++)
            buf[i] = PIRR_ACTION_WAIT;
        static pirr_replay_t rp;
        pirr_replay_open(&rp, &wl, 5);
        const pirr_entity_t *pl = &rp.sim.ents.ents[PIRR_PLAYER_ID];
        assert(!pl->dead);
        long scan = -1;
        while (rp.step < rp.n) {
            pirr_replay_step(&rp);
            if (pl->dead) {
                scan = rp.step;
                break;
            }
        }
        assert(scan > 0);
        /* first() restarts from step 0 and must land on the same step */
        pirr_cond_t dead = { .kind = PIRR_COND_DEAD };
        assert(pirr_replay_first(&rp, &dead) == scan);
        assert(pl->dead);
        /* a never-true condition: needs are clamped at 0, never below */
        pirr_cond_t never = { .kind = PIRR_COND_NEED_LT,
                              .need = PIRR_NEED_THIRST, .thresh = 0.0f };
        assert(pirr_replay_first(&rp, &never) == -1);
        assert(pl->needs.v[PIRR_NEED_THIRST] >= 0.0f);
        pirr_cond_t tile_w = { .kind = PIRR_COND_TILE_EQ,
                               .tile_kind = PIRR_TILE_WATER };
        const long wstep = pirr_replay_first(&rp, &tile_w);
        assert(wstep == -1 ||
               pirr_world_tile(&rp.sim.world, pl->base.x, pl->base.y)->kind
                   == PIRR_TILE_WATER);
        printf("ok: dead at step %ld (first agrees)\n", scan);
    }

    /* shot: P6 header + exact payload size, player pixel is red at the
     * image center. */
    {
        static pirr_replay_t rp;
        pirr_replay_open(&rp, &log, 7);
        while (rp.step < 64)
            pirr_replay_step(&rp);
        FILE *f = tmpfile();
        assert(f);
        pirr_replay_shot(&rp, 2, f);
        const long sz = ftell(f);
        rewind(f);
        char hdr[32];
        assert(fgets(hdr, sizeof hdr, f));   /* P6 */
        assert(strcmp(hdr, "P6\n") == 0);
        int w, h;
        assert(fscanf(f, "%d %d\n255\n", &w, &h) == 2);
        assert(w == h && w == (2 * 2 + 1) * PIRR_SHOT_SCALE);
        assert(sz == (long)(ftell(f)) + 3L * w * h);
        /* center pixel = player red */
        fseek(f, 3L * ((long)h / 2 * w + w / 2), SEEK_CUR);
        unsigned char px[3];
        assert(fread(px, 1, 3, f) == 3);
        assert(px[0] == 230 && px[1] == 40 && px[2] == 40);
        fclose(f);
        printf("ok: shot P6 %dx%d, player pixel red\n", w, h);
    }

    /* Golden replays (cwd = test/): final hash must match "# hash". */
    const char *goldens[] = { "golden/survive-42.log", "golden/walk-42.log" };
    for (size_t g = 0; g < sizeof goldens / sizeof *goldens; g++) {
        pirr_action_log_t gl = { .actions = buf,
                                 .cap = PIRR_ACTION_LOG_CAP_MAX };
        FILE *f = fopen(goldens[g], "r");
        assert(f);
        assert(pirr_action_log_load(f, &gl) == PIRR_ACTION_LOG_OK);
        char line[256];
        uint64_t want = 0;
        rewind(f);
        while (fgets(line, sizeof line, f))
            if (sscanf(line, "# hash %" SCNx64, &want) == 1)
                break;
        fclose(f);
        assert(want != 0);
        check_log(&gl, gl.seed, want);
    }

    printf("test_replay OK\n");
    return 0;
}
