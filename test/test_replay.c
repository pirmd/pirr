/* Replay engine vs a direct sim replay of the same log (synthetic),
 * byte-stable read-only dump/map, stop conditions scanned from step 0,
 * shot is an exact P6; shared helpers (parse_long, log_load). */

#define _POSIX_C_SOURCE 200809L   /* mkstemp, fdopen */

#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "parse.h"
#include "pirr.h"
#include "replay.h"

#define PIRR_SHOT_SCALE 8

static pirr_action_t buf[PIRR_ACTION_LOG_CAP_MAX];

static void
check_log(const pirr_action_log_t *log, uint64_t seed, uint64_t want_final) {
    static pirr_replay_t rp;
    pirr_replay_init(&rp, log, seed);
    while (rp.step < rp.n)
        pirr_replay_step(&rp);
    assert(rp.n == (long)log->n);
    assert(pirr_replay_hash(&rp) == want_final);
    printf("ok: %ld actions, final hash %016" PRIx64 "\n",
           (long)log->n, want_final);
}

/* Shared private helpers used by the app/cli/fuzz binaries: the long
 * parser (bounds, full consumption, any base) and the log-load wrapper
 * exit codes (0 on a valid file, 3 on an unreadable one). */
static void
test_helpers(void) {
    long v = -1;
    assert(pirr_parse_long("42", 0, 100, &v) == 0 && v == 42);
    assert(pirr_parse_long("0x10", 0, 100, &v) == 0 && v == 16);
    assert(pirr_parse_long("-5", -10, 10, &v) == 0 && v == -5);
    assert(pirr_parse_long("10", 0, 9, &v) == -1);
    assert(pirr_parse_long("", 0, 9, &v) == -1);
    assert(pirr_parse_long("12x", 0, 99, &v) == -1);
    assert(pirr_parse_long("abc", 0, 99, &v) == -1);

    static pirr_action_t acts[4];
    pirr_action_log_t log = { .actions = acts, .cap = 4 };
    assert(pirr_log_load("test_replay", "/nonexistent-pirr-log-xyz",
                         &log) == 3);
    char path[] = "/tmp/pirr_log_load_test_XXXXXX";
    const int fd = mkstemp(path);
    assert(fd >= 0);
    FILE *f = fdopen(fd, "w");
    assert(f);
    fputs("pirr-action-log v9\n# seed 42\n\nwait\nmove N\n", f);
    fclose(f);
    assert(pirr_log_load("test_replay", path, &log) == 0);
    assert(log.n == 2 && log.seed == 42);
    unlink(path);
    printf("ok: parse_long bounds, log_load rc 0/3\n");
}

/* Debug shot: P6 image of the (2r+1)-tile square around the player, one
 * color per tile kind; entities yellow, marked tiles get a white corner.
 * Read-only probes. */
static const unsigned char shot_pal[PIRR_TILE_COUNT][3] = {
    {  40,  90, 200 },   /* water */
    { 210, 200, 150 },   /* sand */
    {  70, 160,  70 },   /* grass */
    {  25, 110,  45 },   /* forest */
    { 130, 130, 130 },   /* rock */
};

static void
shot(const pirr_replay_t *rp, int r, FILE *out) {
    assert(rp && out && r >= 0);
    const int side = (2 * r + 1) * PIRR_SHOT_SCALE;
    const pirr_entity_t *pl = &rp->sim.ents.ents[PIRR_PLAYER_ID];
    fprintf(out, "P6\n%d %d\n255\n", side, side);
    for (int py = 0; py < side; py++)
        for (int px = 0; px < side; px++) {
            const int tx = pl->base.x - r + px / PIRR_SHOT_SCALE;
            const int ty = pl->base.y - r + py / PIRR_SHOT_SCALE;
            unsigned char rgb[3];
            if (tx == pl->base.x && ty == pl->base.y) {
                rgb[0] = 230; rgb[1] = 40; rgb[2] = 40;    /* player */
            } else {
                const rlk_tile_t t =
                    pirr_world_tile_anywhere(&rp->sim.world, tx, ty);
                if (t.kind < PIRR_TILE_COUNT)
                    for (int c = 0; c < 3; c++)
                        rgb[c] = shot_pal[t.kind][c];
                else
                    rgb[0] = rgb[1] = rgb[2] = 0;
                if ((t.flags & PIRR_TILE_FLAG_MARKED) &&
                    px % PIRR_SHOT_SCALE == 0 && py % PIRR_SHOT_SCALE == 0)
                    rgb[0] = rgb[1] = rgb[2] = 255;         /* marked */
                for (int e = 0; e < rp->sim.ents.n; e++) {
                    const pirr_entity_t *en = &rp->sim.ents.ents[e];
                    if (en != pl && en->base.x == tx && en->base.y == ty) {
                        rgb[0] = 230; rgb[1] = 230; rgb[2] = 60;  /* ent */
                    }
                }
            }
            fwrite(rgb, 1, 3, out);
        }
}

int
main(void) {
    test_helpers();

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

    /* dump/map at step K: byte-stable output, hash line matches, map
     * probes are read-only. */
    {
        static pirr_replay_t rp;
        pirr_replay_init(&rp, &log, 7);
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
        char *got = fgets(line, sizeof line, f);   /* header line */
        assert(got);
        while (fgets(line, sizeof line, f)) {
            if (rows == 2 && line[2] == '@')
                at_center = 1;
            rows++;
        }
        fclose(f);
        assert(rows == 5 && at_center);
        assert(pirr_replay_hash(&rp) == h);   /* probes are read-only */
    }

    /* Stop conditions: an all-wait log dies of thirst; the manual scan
     * re-derives dead from the raw state, an independent truth for
     * first(). */
    {
        pirr_action_log_t wl = { .actions = buf, .cap = PIRR_ACTION_LOG_CAP_MAX };
        wl.n = 100000;   /* thirst death needs ~2.5 days of 10 s waits */
        wl.seed = 5;
        for (long i = 0; i < (long)wl.n; i++)
            buf[i] = PIRR_ACTION_WAIT;
        static pirr_replay_t rp;
        pirr_replay_init(&rp, &wl, 5);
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

    /* shot: exact P6 payload, player pixel red at the image center. */
    {
        static pirr_replay_t rp;
        pirr_replay_init(&rp, &log, 7);
        while (rp.step < 64)
            pirr_replay_step(&rp);
        FILE *f = tmpfile();
        assert(f);
        shot(&rp, 2, f);
        const long sz = ftell(f);
        rewind(f);
        char hdr[32];
        char *got = fgets(hdr, sizeof hdr, f);   /* "P6" */
        assert(got);
        assert(strcmp(hdr, "P6\n") == 0);
        int w, h;
        const int ns = fscanf(f, "%d %d\n255\n", &w, &h);
        assert(ns == 2);
        assert(w == h && w == (2 * 2 + 1) * PIRR_SHOT_SCALE);
        const long pos = ftell(f);
        assert(sz == pos + 3L * w * h);
        fseek(f, 3L * ((long)h / 2 * w + w / 2), SEEK_CUR);
        unsigned char px[3];
        const size_t nr = fread(px, 1, 3, f);
        assert(nr == 3);
        assert(px[0] == 230 && px[1] == 40 && px[2] == 40);
        fclose(f);
        printf("ok: shot P6 %dx%d, player pixel red\n", w, h);
    }

    printf("test_replay OK\n");
    return 0;
}
