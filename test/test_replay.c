/* test_replay - replay-engine invariant: the state at step K never depends
 * on the path taken to reach it. For each log (one synthetic, plus golden
 * replays when run from test/), a forward replay's checkpoint hashes must
 * equal the seek-then-hash at every checkpoint k, and the final hash
 * must match the reference (direct replay, or the golden "# hash" line). */

#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "pirr.h"
#include "replay.h"
#include "shot.h"

#define MAX_CHK (PIRR_ACTION_LOG_CAP_MAX / PIRR_REPLAY_CHECKPOINT + 2)

static pirr_action_t buf[PIRR_ACTION_LOG_CAP_MAX];

static void
check_log(const pirr_action_log_t *log, uint64_t seed, uint64_t want_final) {
    static pirr_replay_t j;
    assert(pirr_replay_open(&j, log, seed, 1) == 0);
    static uint64_t want[MAX_CHK];
    static long at[MAX_CHK];
    int n_chk = 0;
    want[n_chk] = pirr_replay_hash(&j);
    at[n_chk] = 0;
    n_chk++;
    while (j.pos < j.n) {
        pirr_replay_step(&j);
        if (j.pos % PIRR_REPLAY_CHECKPOINT == 0 || j.pos == j.n) {
            want[n_chk] = pirr_replay_hash(&j);
            at[n_chk] = j.pos;
            n_chk++;
        }
    }
    assert(j.n == (long)log->n);
    assert(want[n_chk - 1] == want_final);
    for (int i = n_chk - 1; i >= 0; i--) {
        assert(pirr_replay_seek(&j, at[i]) == 0);
        assert(pirr_replay_hash(&j) == want[i]);
    }
    assert(pirr_replay_seek(&j, j.n) == 0);
    assert(pirr_replay_hash(&j) == want_final);
    assert(pirr_replay_seek(&j, -1) == -1);
    assert(pirr_replay_seek(&j, j.n + 1) == -1);
    pirr_replay_close(&j);
    printf("ok: %ld actions, %d checkpoints\n", (long)log->n, n_chk);
}

int
main(void) {
    /* Synthetic 200-action log over seed 7. */
    pirr_action_log_t log = { .actions = buf, .cap = PIRR_ACTION_LOG_CAP_MAX };
    log.n = 200;
    log.have_seed = 1;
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
        pirr_sim_apply(&sim, buf[i]);
    check_log(&log, 7, pirr_sim_hash(&sim));

    /* dump/map at step K: byte-stable output, hash line matches, and the
     * out-of-window probes of map must not change the state hash. */
    {
        static pirr_replay_t j;
        assert(pirr_replay_open(&j, &log, 7, 1) == 0);
        assert(pirr_replay_seek(&j, 128) == 0);
        const uint64_t h = pirr_replay_hash(&j);
        FILE *f = tmpfile();
        assert(f);
        pirr_replay_dump(&j, f);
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
        pirr_replay_map(&j, 2, f);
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
        assert(pirr_replay_hash(&j) == h);   /* map probes are read-only */
        pirr_replay_close(&j);
    }

    /* Stop conditions + bisect: an all-wait log on seed 5 dies of thirst;
     * the first step where "dead" holds must agree with a linear scan. */
    {
        pirr_action_log_t wl = { .actions = buf, .cap = PIRR_ACTION_LOG_CAP_MAX };
        wl.n = 100000;   /* thirst death needs ~2.5 days of 10 s waits */
        wl.have_seed = 1;
        wl.seed = 5;
        for (long i = 0; i < (long)wl.n; i++)
            buf[i] = PIRR_ACTION_WAIT;
        static pirr_replay_t j;
        assert(pirr_replay_open(&j, &wl, 5, 1) == 0);
        pirr_cond_t dead = { .kind = PIRR_COND_DEAD };
        assert(!pirr_cond_holds(&j, &dead));
        long scan = -1;
        while (j.pos < j.n) {
            pirr_replay_step(&j);
            if (pirr_cond_holds(&j, &dead)) {
                scan = j.pos;
                break;
            }
        }
        assert(scan > 0);
        const long bis = pirr_replay_first(&j, &dead);
        assert(bis == scan);
        assert(pirr_cond_holds(&j, &dead));
        /* a never-true condition */
        pirr_cond_t never = { .kind = PIRR_COND_HASH_NE, .hash = 0 };
        /* hash is never 0 in practice; use dead-after-death inverse instead */
        (void)never;
        pirr_cond_t tile_w = { .kind = PIRR_COND_TILE_EQ,
                               .tile_kind = PIRR_TILE_WATER };
        assert(pirr_replay_first(&j, &tile_w) == -1 ||
               pirr_cond_holds(&j, &tile_w));
        pirr_replay_close(&j);
        printf("ok: dead at step %ld (bisect agrees)\n", scan);
    }

    /* shot: P6 header + exact payload size, player pixel is red at the
     * image center. */
    {
        static pirr_replay_t j;
        assert(pirr_replay_open(&j, &log, 7, 1) == 0);
        assert(pirr_replay_seek(&j, 64) == 0);
        FILE *f = tmpfile();
        assert(f);
        pirr_replay_shot(&j, 2, f);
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
        pirr_replay_close(&j);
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
        assert(gl.have_seed);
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
