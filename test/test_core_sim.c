#define _POSIX_C_SOURCE 200809L   /* mkstemp, fdopen, unlink */

#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "pirr.h"

#define MOVE(dx_, dy_) ((pirr_action_t){ .kind = PIRR_ACT_MOVE, \
                                          .dx = (int8_t)(dx_), .dy = (int8_t)(dy_) })

static const pirr_action_t script[] = {
    MOVE(1, 0), MOVE(1, 0), MOVE(1, 0), MOVE(0, 1), MOVE(0, 1),
    PIRR_ACTION_WAIT, MOVE(-1, 0), MOVE(0, -1), MOVE(0, 1),
};

/* Same seed + same action log -> same state hash. */
static void
test_sim_determinism(void) {
    static pirr_world_buffers_t b1, b2;
    pirr_sim_t s1, s2;
    pirr_sim_init(&s1, 7, &b1);
    pirr_sim_init(&s2, 7, &b2);
    assert(pirr_sim_hash(&s1) == pirr_sim_hash(&s2));
    for (size_t i = 0; i < sizeof(script) / sizeof(script[0]); i++) {
        pirr_sim_step(&s1, script[i]);
        pirr_sim_step(&s2, script[i]);
    }
    assert(pirr_sim_hash(&s1) == pirr_sim_hash(&s2));
}

/* Action costs in seconds: move 2 (diagonal 3), wait 10, place 10, drink 60,
 * take 10, cut 240, eat 300, rest 600, sleep 28800 (8 h max), clean 60,
 * none 0. */
static void
test_action_costs(void) {
    assert(PIRR_COST_MOVE_S == 2 && PIRR_COST_MOVE_DIAG_S == 3 &&
           PIRR_COST_WAIT_S == 10 &&
           PIRR_COST_PLACE_S == 10 && PIRR_COST_DRINK_S == 60 &&
           PIRR_COST_TAKE_S == 10 && PIRR_COST_CUT_S == 240 &&
           PIRR_COST_EAT_S == 300 && PIRR_COST_REST_S == 600 &&
           PIRR_COST_SLEEP_S == 28800 && PIRR_COST_CLEAN_S == 60);
    assert(pirr_action_cost(&(pirr_action_t){ .kind = PIRR_ACT_MOVE,
                                               .dx = 1 })
           == PIRR_COST_MOVE_S);
    assert(pirr_action_cost(&(pirr_action_t){ .kind = PIRR_ACT_MOVE,
                                               .dx = 1, .dy = 1 })
           == PIRR_COST_MOVE_DIAG_S);
    assert(pirr_action_cost(&(pirr_action_t){ .kind = PIRR_ACT_WAIT }) == PIRR_COST_WAIT_S);
    assert(pirr_action_cost(&(pirr_action_t){ .kind = PIRR_ACT_PLACE }) == PIRR_COST_PLACE_S);
    assert(pirr_action_cost(&(pirr_action_t){ .kind = PIRR_ACT_DRINK }) == PIRR_COST_DRINK_S);
    assert(pirr_action_cost(&(pirr_action_t){ .kind = PIRR_ACT_TAKE }) == PIRR_COST_TAKE_S);
    assert(pirr_action_cost(&(pirr_action_t){ .kind = PIRR_ACT_CUT }) == PIRR_COST_CUT_S);
    assert(pirr_action_cost(&(pirr_action_t){ .kind = PIRR_ACT_EAT }) == PIRR_COST_EAT_S);
    assert(pirr_action_cost(&(pirr_action_t){ .kind = PIRR_ACT_REST }) == PIRR_COST_REST_S);
    assert(pirr_action_cost(&(pirr_action_t){ .kind = PIRR_ACT_SLEEP }) == PIRR_COST_SLEEP_S);
    assert(pirr_action_cost(&(pirr_action_t){ .kind = PIRR_ACT_CLEAN }) == PIRR_COST_CLEAN_S);
    assert(pirr_action_cost(&(pirr_action_t){ .kind = PIRR_ACT_NONE }) == 0);
}

/* Clock in seconds: starts at J1 08:00, and the sum of the applied action
 * costs equals the clock advance. */
static void
test_sim_clock(void) {
    static pirr_world_buffers_t b1;
    pirr_sim_t s;
    pirr_sim_init(&s, 7, &b1);
    assert(s.turn == PIRR_CLOCK_START_S);
    uint64_t cost_sum = 0;
    for (size_t i = 0; i < sizeof(script) / sizeof(script[0]); i++) {
        cost_sum += pirr_action_cost(&script[i]);
        pirr_sim_step(&s, script[i]);
        assert(s.turn == PIRR_CLOCK_START_S + cost_sum);
    }
}

/* Per-step invariant check: over the scripted walk all flags stay set and
 * the accumulated advances equal the clock advance. */
static void
test_sim_check_step(void) {
    static pirr_world_buffers_t b1;
    pirr_sim_t s;
    pirr_sim_init(&s, 7, &b1);
    pirr_sim_step_check_t step = { 1, 1, 1, 1 };
    uint64_t cost_sum = 0;
    const uint64_t clock0 = s.turn;
    for (size_t i = 0; i < sizeof(script) / sizeof(script[0]); i++) {
        const uint64_t prev = s.turn;
        float prev_needs[PIRR_MAX_ENTITIES * PIRR_NEED_COUNT];
        pirr_sim_capture_needs(&s, prev_needs);
        pirr_sim_step(&s, script[i]);
        pirr_sim_check_step(&s, &script[i], prev, prev_needs, &cost_sum,
                            &step);
    }
    assert(step.cost_ok && step.entities_ok && step.needs_ok
           && step.needs_mono_ok);
    assert(s.turn == clock0 + cost_sum);
}

/* The per-step invariants read directly: they hold over the scripted
 * walk, and a corrupted POD field trips them (the fuzz harness reads
 * the same functions over adversarial states). */
static void
test_sim_invariants_direct(void) {
    static pirr_world_buffers_t b1;
    pirr_sim_t s;
    pirr_sim_init(&s, 7, &b1);
    for (size_t i = 0; i < sizeof(script) / sizeof(script[0]); i++)
        pirr_sim_step(&s, script[i]);
    assert(pirr_sim_entities_inside_window(&s));
    assert(pirr_sim_needs_in_bounds(&s));
    const int x = s.ents.ents[0].base.x;
    s.ents.ents[0].base.x += 1 << 20;
    assert(!pirr_sim_entities_inside_window(&s));
    s.ents.ents[0].base.x = x;
    assert(pirr_sim_entities_inside_window(&s));
    const float v = s.ents.ents[0].needs.v[PIRR_NEED_THIRST];
    s.ents.ents[0].needs.v[PIRR_NEED_THIRST] = 2.0f;
    assert(!pirr_sim_needs_in_bounds(&s));
    s.ents.ents[0].needs.v[PIRR_NEED_THIRST] = v;
    assert(pirr_sim_needs_in_bounds(&s));
}

/* PIRR_ACT_NONE is the zero value and a no-op: no move, no clock advance,
 * hash unchanged. */
static void
test_sim_none_noop(void) {
    static pirr_world_buffers_t b1;
    pirr_sim_t s;
    pirr_sim_init(&s, 7, &b1);
    assert(PIRR_ACT_NONE == 0);
    assert(((pirr_action_t){0}).kind == PIRR_ACT_NONE);
    uint64_t h0 = pirr_sim_hash(&s);
    assert(pirr_sim_step(&s, PIRR_ACTION_NONE) == 0);
    assert(s.turn == PIRR_CLOCK_START_S);
    assert(pirr_sim_hash(&s) == h0);
}

/* Movement consistency: a MOVE succeeds iff the target tile is inside the
 * loaded window and enterable (water blocks); the clock advances by the
 * move cost either way. */
static void
test_sim_move_enterable_only(void) {
    static const int8_t dirs[8][2] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1},
                                       {1, 1}, {1, -1}, {-1, 1}, {-1, -1} };
    for (int d = 0; d < 8; d++) {
        static pirr_world_buffers_t b1;
        pirr_sim_t s;
        pirr_sim_init(&s, 7, &b1);
        pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
        assert(p);
        const int nx = p->base.x + dirs[d][0], ny = p->base.y + dirs[d][1];
        const rlk_tile_t *t = pirr_world_tile(&s.world, nx, ny);
        const int expect = (t && pirr_tile_enterable(t->kind)) ? 1 : 0;
        const uint64_t cost = (dirs[d][0] != 0 && dirs[d][1] != 0)
                              ? PIRR_COST_MOVE_DIAG_S : PIRR_COST_MOVE_S;
        int r = pirr_sim_step(&s, MOVE(dirs[d][0], dirs[d][1]));
        assert(r == expect);
        assert(s.turn == PIRR_CLOCK_START_S + cost);
        if (expect) {
            assert(p->base.x == nx && p->base.y == ny);
        }
    }
}

/* Long straight walk (seed 205 walks west across several chunks): no
 * crash, the player always stays inside the loaded window, window tiles
 * stay seam-coherent, the window slides with the player, and blocked
 * moves still cost their time. */
static void
test_sim_long_walk_seams(void) {
    static pirr_world_buffers_t b1;
    pirr_sim_t s;
    pirr_sim_init(&s, 205, &b1);
    const int win_cx0 = s.world.win_cx;
    int moved = 0;
    for (int i = 0; i < 300; i++) {
        moved += pirr_sim_step(&s, MOVE(-1, 0));
        const pirr_entity_t *p = &s.ents.ents[PIRR_PLAYER_ID];
        assert(rlk_tilemap_get(&s.world.tm, p->base.x, p->base.y) != NULL);
        if (i % 64 == 63) {
            /* seam spot check: window tile == single-tile world eval */
            rlk_tile_t single;
            rlk_world_tile(&s.world.rw, p->base.x, p->base.y, &single);
            assert(memcmp(pirr_world_tile(&s.world, p->base.x, p->base.y),
                          &single, sizeof(single)) == 0);
        }
    }
    assert(s.turn == PIRR_CLOCK_START_S + 300 * PIRR_COST_MOVE_S);
    assert(moved >= 2 * PIRR_CHUNK_SIZE);  /* crossed chunk boundaries */
    assert(s.world.win_cx < win_cx0);         /* the window slid west */
}

/* Determinism of the long walk: same seed + same log -> same hash. */
static void
test_sim_long_walk_deterministic(void) {
    static pirr_world_buffers_t b1, b2;
    pirr_sim_t s1, s2;
    pirr_sim_init(&s1, 42, &b1);
    pirr_sim_init(&s2, 42, &b2);
    for (int i = 0; i < 500; i++) {
        pirr_action_t a = (i % 3 == 0) ? MOVE(0, 1) : MOVE(1, 0);
        pirr_sim_step(&s1, a);
        pirr_sim_step(&s2, a);
    }
    assert(pirr_sim_hash(&s1) == pirr_sim_hash(&s2));
}

/* Action kind words. */
static void
test_act_kind_name(void) {
    assert(strcmp(pirr_act_kind_name(PIRR_ACT_MOVE), "move") == 0);
    assert(strcmp(pirr_act_kind_name(PIRR_ACT_CLEAN), "clean") == 0);
    assert(strcmp(pirr_act_kind_name(PIRR_ACT_COUNT), "unknown") == 0);
    assert(strcmp(pirr_act_kind_name(200), "unknown") == 0);
}

/* Action log parsing. */
static void
test_action_log_parse(void) {
    pirr_action_t a;
    assert(pirr_action_log_parse("move N\n", &a) == 1);
    assert(a.kind == PIRR_ACT_MOVE && a.dx == 0 && a.dy == -1);
    assert(pirr_action_log_parse("move E", &a) == 1 && a.dx == 1 && a.dy == 0);
    assert(pirr_action_log_parse("move NE", &a) == 1 && a.dx == 1 && a.dy == -1);
    assert(pirr_action_log_parse("move SW", &a) == 1 && a.dx == -1 && a.dy == 1);
    assert(pirr_action_log_parse("move nE", &a) == -1);   /* case-sensitive */
    assert(pirr_action_log_parse("wait", &a) == 1 && a.kind == PIRR_ACT_WAIT);
    assert(pirr_action_log_parse("  wait  \n", &a) == 1);
    assert(pirr_action_log_parse("# comment\n", &a) == 0);
    assert(pirr_action_log_parse("\n", &a) == 0);
    assert(pirr_action_log_parse("place\n", &a) == 1 && a.kind == PIRR_ACT_PLACE);
    assert(pirr_action_log_parse("place x", &a) == -1);
    assert(pirr_action_log_parse("wait x", &a) == -1);
    assert(pirr_action_log_parse("jump", &a) == -1);
    assert(pirr_action_log_parse("move X", &a) == -1);
    assert(pirr_action_log_parse("move N junk", &a) == -1);
    assert(pirr_action_log_parse("move", &a) == -1);
    assert(pirr_action_log_parse("drink\n", &a) == 1 && a.kind == PIRR_ACT_DRINK);
    assert(pirr_action_log_parse("take", &a) == 1 && a.kind == PIRR_ACT_TAKE);
    assert(pirr_action_log_parse("cut", &a) == 1 && a.kind == PIRR_ACT_CUT);
    assert(pirr_action_log_parse("eat 0\n", &a) == 1 && a.kind == PIRR_ACT_EAT &&
           a.arg == 0);
    assert(pirr_action_log_parse("eat 12", &a) == 1 && a.arg == 12);
    assert(pirr_action_log_parse("eat", &a) == -1);
    assert(pirr_action_log_parse("eat x", &a) == -1);
    assert(pirr_action_log_parse("eat 256", &a) == -1);
    assert(pirr_action_log_parse("eat 1 x", &a) == -1);
    assert(pirr_action_log_parse("drink x", &a) == -1);
    assert(pirr_action_log_parse("rest\n", &a) == 1 && a.kind == PIRR_ACT_REST);
    assert(pirr_action_log_parse("sleep\n", &a) == 1 && a.kind == PIRR_ACT_SLEEP);
    assert(pirr_action_log_parse("sleep x", &a) == -1);
    assert(pirr_action_log_parse("rest 1", &a) == -1);
    assert(pirr_action_log_parse("clean\n", &a) == 1 && a.kind == PIRR_ACT_CLEAN);
    assert(pirr_action_log_parse("clean x", &a) == -1);
    assert(pirr_action_log_parse("wait\r\n", &a) == -1);   /* LF-only */
    assert(pirr_action_log_parse("move N\r\n", &a) == -1);
    assert(pirr_action_log_parse("# c\r\n", &a) == -1);
}

/* Action format: parse(format(a)) == a for every valid action. */
static void
test_action_log_format_roundtrip(void) {
    static const pirr_action_t acts[] = {
        PIRR_ACTION_WAIT, PIRR_ACTION_PLACE, PIRR_ACTION_DRINK,
        PIRR_ACTION_TAKE, PIRR_ACTION_CUT, PIRR_ACTION_REST,
        PIRR_ACTION_SLEEP, PIRR_ACTION_CLEAN,
        { .kind = PIRR_ACT_EAT, .arg = 0 },
        { .kind = PIRR_ACT_EAT, .arg = 255 },
        { .kind = PIRR_ACT_MOVE, .dx = 0, .dy = -1 },   /* N */
        { .kind = PIRR_ACT_MOVE, .dx = 1, .dy = 0 },    /* E */
        { .kind = PIRR_ACT_MOVE, .dx = 0, .dy = 1 },    /* S */
        { .kind = PIRR_ACT_MOVE, .dx = -1, .dy = 0 },   /* W */
        { .kind = PIRR_ACT_MOVE, .dx = 1, .dy = -1 },   /* NE */
        { .kind = PIRR_ACT_MOVE, .dx = -1, .dy = -1 },  /* NW */
        { .kind = PIRR_ACT_MOVE, .dx = 1, .dy = 1 },    /* SE */
        { .kind = PIRR_ACT_MOVE, .dx = -1, .dy = 1 },   /* SW */
    };
    for (size_t i = 0; i < sizeof acts / sizeof acts[0]; i++) {
        char buf[32], line[40];
        const int n = pirr_action_log_format(&acts[i], buf, sizeof buf);
        assert(n > 0 && (size_t)n < sizeof buf);
        char small[8];
        assert(pirr_action_log_format(&acts[i], small, (size_t)n) == -1);
        snprintf(line, sizeof line, "%s\n", buf);
        pirr_action_t back;
        assert(pirr_action_log_parse(line, &back) == 1);
        assert(memcmp(&back, &acts[i], sizeof back) == 0);
    }
    pirr_action_t none = PIRR_ACTION_NONE;
    char buf[32];
    assert(pirr_action_log_format(&none, buf, sizeof buf) == -1);
    pirr_action_t bad = { .kind = PIRR_ACT_MOVE, .dx = 2, .dy = 0 };
    assert(pirr_action_log_format(&bad, buf, sizeof buf) == -1);
}

/* Log fork: header + seed comment + k actions + extra, readable back. */
static void
test_action_log_fork(void) {
    static pirr_action_t buf[PIRR_ACTION_LOG_CAP_MAX];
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
        case 2: buf[i] = PIRR_ACTION_WAIT; break;
        case 4: buf[i] = PIRR_ACTION_REST; break;
        case 6: buf[i] = PIRR_ACTION_DRINK; break;
        default:
            buf[i] = (pirr_action_t){ .kind = PIRR_ACT_MOVE, .dx = -1 };
            break;
        }
    }

    pirr_action_t extra[2] = {
        { .kind = PIRR_ACT_MOVE, .dx = 0, .dy = -1 },
        PIRR_ACTION_DRINK,
    };
    FILE *f = tmpfile();
    assert(f);
    assert(pirr_action_log_fork(&log, 100, extra, 2, f) == 0);
    assert(pirr_action_log_fork(&log, -1, NULL, 0, f) == -1);
    assert(pirr_action_log_fork(&log, (long)log.n + 1, NULL, 0, f) == -1);
    rewind(f);
    static pirr_action_t buf2[PIRR_ACTION_LOG_CAP_MAX];
    pirr_action_log_t fl = { .actions = buf2, .cap = PIRR_ACTION_LOG_CAP_MAX };
    assert(pirr_action_log_load(f, &fl) == PIRR_ACTION_LOG_OK);
    fclose(f);
    assert(fl.n == 102 && fl.have_seed && fl.seed == 7);
    assert(memcmp(fl.actions, buf, 100 * sizeof(pirr_action_t)) == 0);
    assert(memcmp(fl.actions + 100, extra, sizeof extra) == 0);
}

/* Whole-log loader: header check, seed comment, action count, and each
 * error code (bad header, malformed line with err_line, cap exceeded). */
static void
test_action_log_load(void) {
    static pirr_action_t acts[4];
    pirr_action_log_t log = { .actions = acts, .cap = 4 };
    FILE *f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 42\n\nmove N\nwait\n# c\nmove NE\n",
          f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_OK);
    fclose(f);
    assert(log.n == 3 && log.have_seed && log.seed == 42);
    assert(acts[0].kind == PIRR_ACT_MOVE && acts[0].dy == -1);
    assert(acts[1].kind == PIRR_ACT_WAIT && acts[2].kind == PIRR_ACT_MOVE &&
           acts[2].dx == 1 && acts[2].dy == -1);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v8\nwait\n", f);
    rewind(f);
    log.n = 99;
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_HEADER);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\njump\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    assert(strstr(log.err_line, "jump") != NULL);
    fclose(f);

    /* malformed "# seed" lines are rejected, not silently read as seed 0 */
    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed abc\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    assert(strstr(log.err_line, "# seed abc") != NULL);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed \n", f);  /* space then LF */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed ", f);   /* no value, no LF */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    assert(strstr(log.err_line, "# seed") != NULL);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 12x\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed -1\n", f);  /* no sign wrap */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 0x2a\n", f);  /* decimal only */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed +1\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 1\n# seed 2\n", f);  /* one seed line */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 052\nwait\n", f);  /* not octal */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_OK);
    assert(log.have_seed && log.seed == 52 && log.n == 1);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\n# seed 42\r\n", f);   /* LF-only format */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\nwait\r\n", f);         /* CR in an action line */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\r\nwait\n", f);        /* CRLF header rejected */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_HEADER);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9 junk\nwait\n", f);     /* junk after the magic */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_HEADER);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("move N\n", f);                            /* header must be magic */
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_HEADER);
    fclose(f);

    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\nwait\nwait\nwait\nwait\nwait\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_CAP);
    fclose(f);

    /* an overlong line is rejected, not split into re-parsed fragments
     * ("wait" + padding would parse as a valid wait, the tail as drink) */
    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\nwait", f);
    for (int i = 0; i < 300; i++)
        fputc(' ', f);
    fputs("drink\n", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_E_LINE);
    assert(strstr(log.err_line, "wait") != NULL);
    fclose(f);

    /* a final line without trailing newline still loads */
    f = tmpfile();
    assert(f);
    fputs("pirr-action-log v9\nwait", f);
    rewind(f);
    assert(pirr_action_log_load(f, &log) == PIRR_ACTION_LOG_OK);
    assert(log.n == 1 && acts[0].kind == PIRR_ACT_WAIT);
    fclose(f);
}

/* The path loader opens, loads and closes by itself; an unopenable path
 * is its own error code. */
static void
test_action_log_load_path(void) {
    static pirr_action_t acts[4];
    pirr_action_log_t log = { .actions = acts, .cap = 4 };
    char path[] = "/tmp/pirr-load-path-XXXXXX";
    const int fd = mkstemp(path);
    assert(fd >= 0);
    FILE *f = fdopen(fd, "w");
    assert(f);
    assert(fputs("pirr-action-log v9\n# seed 42\nmove N\nwait\n", f) >= 0);
    assert(fclose(f) == 0);
    assert(pirr_action_log_load_path(path, &log) == PIRR_ACTION_LOG_OK);
    assert(log.n == 2 && log.have_seed && log.seed == 42);
    assert(acts[0].kind == PIRR_ACT_MOVE && acts[1].kind == PIRR_ACT_WAIT);
    assert(unlink(path) == 0);
    assert(pirr_action_log_load_path(path, &log) == PIRR_ACTION_LOG_E_OPEN);
}

/* PLACE poses a marker on the player's tile: the flag is set in the loaded
 * window and in single-tile evaluation (the trace), the terrain kind is
 * unchanged, the action costs its time on the clock and is not a move, and
 * the state hash changes. Deterministic across two sims. */
static void
test_sim_place_marks_tile(void) {
    static pirr_world_buffers_t b1, b2;
    pirr_sim_t s1, s2;
    pirr_sim_init(&s1, 7, &b1);
    pirr_sim_init(&s2, 7, &b2);
    pirr_entity_t *p = pirr_entity_get(&s1.ents, PIRR_PLAYER_ID);
    assert(p);
    const rlk_tile_t *before = pirr_world_tile(&s1.world, p->base.x, p->base.y);
    assert(before && !(before->flags & PIRR_TILE_FLAG_MARKED));
    const uint64_t h0 = pirr_sim_hash(&s1);
    assert(pirr_sim_step(&s1, PIRR_ACTION_PLACE) == 0);   /* not a move */
    assert(s1.turn == PIRR_CLOCK_START_S + PIRR_COST_PLACE_S);
    assert(pirr_sim_hash(&s1) != h0);
    const rlk_tile_t *t = pirr_world_tile(&s1.world, p->base.x, p->base.y);
    assert(t && (t->flags & PIRR_TILE_FLAG_MARKED));
    assert(t->kind == before->kind);
    rlk_tile_t single;
    rlk_world_tile(&s1.world.rw, p->base.x, p->base.y, &single);
    assert(single.flags & PIRR_TILE_FLAG_MARKED);
    assert(s1.world.rw.ndiffs == 1);
    pirr_sim_step(&s2, PIRR_ACTION_PLACE);
    assert(pirr_sim_hash(&s1) == pirr_sim_hash(&s2));
}

/* Sim save/load: a save holds the whole state (clock, entities, world with
 * traces); loading it into a fresh same-seed sim preserves the state hash
 * and the posed marker, and re-syncs the window on the player. A save from
 * another seed is rejected. */
static void
test_sim_save_load_roundtrip(void) {
    static pirr_world_buffers_t b1, b2, b3;
    pirr_sim_t a, b, c;
    pirr_sim_init(&a, 42, &b1);
    for (size_t i = 0; i < sizeof(script) / sizeof(script[0]); i++)
        pirr_sim_step(&a, script[i]);
    pirr_sim_step(&a, PIRR_ACTION_PLACE);
    pirr_entity_t *pa0 = pirr_entity_get(&a.ents, PIRR_PLAYER_ID);
    assert(pa0);
    pa0->dead = 1;   /* the dead flag is saved and folded in the hash */
    pa0->dead_cause = PIRR_DEATH_THIRST;
    pa0->wound = (pirr_wound_t){ .state = PIRR_WOUND_FRESH, .severity = 2 };
    const uint64_t h = pirr_sim_hash(&a);

    FILE *f = tmpfile();
    assert(f);
    assert(pirr_sim_save(&a, f) == RLK_OK);

    /* on-disk header is little-endian: magic "PSIM" LSB first, version 8 */
    rewind(f);
    uint8_t hdr[8];
    const size_t got = fread(hdr, 1, sizeof hdr, f);
    assert(got == sizeof hdr);
    assert(hdr[0] == 0x4D && hdr[1] == 0x49 && hdr[2] == 0x53 && hdr[3] == 0x50);
    assert(hdr[4] == 8 && hdr[5] == 0 && hdr[6] == 0 && hdr[7] == 0);

    pirr_sim_init(&b, 42, &b2);
    rewind(f);
    assert(pirr_sim_load(&b, f) == RLK_OK);
    assert(b.turn == a.turn);
    assert(pirr_sim_hash(&b) == h);

    /* save -> load -> save is byte-identical */
    FILE *f2 = tmpfile();
    assert(f2);
    assert(pirr_sim_save(&b, f2) == RLK_OK);
    rewind(f);
    rewind(f2);
    for (;;) {
        const int c1 = fgetc(f), c2 = fgetc(f2);
        assert(c1 == c2);
        if (c1 == EOF) break;
    }
    fclose(f2);
    pirr_entity_t *p = pirr_entity_get(&b.ents, PIRR_PLAYER_ID);
    const pirr_entity_t *pa = pirr_entity_get(&a.ents, PIRR_PLAYER_ID);
    assert(p && p->base.x == pa->base.x && p->base.y == pa->base.y);
    /* needs, wound, dead flag and cause survive the roundtrip */
    assert(memcmp(&p->needs, &pa->needs, sizeof p->needs) == 0);
    assert(p->wound.severity == pa->wound.severity &&
           p->wound.state == pa->wound.state);
    assert(p->dead == pa->dead && p->dead == 1);
    assert(p->dead_cause == pa->dead_cause &&
           p->dead_cause == PIRR_DEATH_THIRST);
    assert(pa->needs.v[PIRR_NEED_THIRST] < 1.0f);   /* the script drained it */
    const rlk_tile_t *t = pirr_world_tile(&b.world, p->base.x, p->base.y);
    assert(t && (t->flags & PIRR_TILE_FLAG_MARKED));
    rlk_tile_t single;
    rlk_world_tile(&b.world.rw, p->base.x, p->base.y, &single);
    assert(single.flags & PIRR_TILE_FLAG_MARKED);

    pirr_sim_init(&c, 43, &b3);
    rewind(f);
    assert(pirr_sim_load(&c, f) == RLK_E_INVALID);
    fclose(f);
}

/* Corrupted save: a need float outside [0,1] (or NaN, which fails both
 * bounds) is rejected at load, before it can violate the invariant. */
static void
test_sim_load_rejects_bad_needs(void) {
    static pirr_world_buffers_t b1, b2;
    pirr_sim_t a, b;
    pirr_sim_init(&a, 42, &b1);
    FILE *f = tmpfile();
    assert(f);
    assert(pirr_sim_save(&a, f) == RLK_OK);
    /* first need float at offset 36: 8 hdr + 8 seed + 8 turn + 4 n + 4 x
     * + 4 y, little-endian; 2.0f, -1.0f, quiet NaN */
    static const uint32_t bad[] = { 0x40000000, 0xBF800000, 0x7FC00000 };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        assert(fseek(f, 36, SEEK_SET) == 0);
        for (int k = 0; k < 4; k++)
            assert(fputc((int)((bad[i] >> (8 * k)) & 0xFF), f) != EOF);
        rewind(f);
        pirr_sim_init(&b, 42, &b2);
        assert(pirr_sim_load(&b, f) == RLK_E_INVALID);
    }
    /* with the float intact the same save still loads */
    rewind(f);
    assert(pirr_sim_save(&a, f) == RLK_OK);
    rewind(f);
    pirr_sim_init(&b, 42, &b2);
    assert(pirr_sim_load(&b, f) == RLK_OK);
    assert(pirr_sim_hash(&b) == pirr_sim_hash(&a));
    fclose(f);
}

/* Spawn invariant: over many seeds the player never starts on water and
 * always stands inside the loaded window. */
static void
test_sim_spawn_enterable(void) {
    static pirr_world_buffers_t buf;
    for (uint64_t s = 0; s < 256; s++) {
        pirr_sim_t sim;
        pirr_sim_init(&sim, s, &buf);
        const pirr_entity_t *p = &sim.ents.ents[PIRR_PLAYER_ID];
        const rlk_tile_t *t = rlk_tilemap_get(&sim.world.tm, p->base.x, p->base.y);
        const int enterable = t && pirr_tile_enterable(t->kind);
        assert(enterable);
    }
}

/* Find a seed whose spawn tile is mild (temperature >= 10 deg C). */
static uint64_t
mild_seed(void) {
    static pirr_world_buffers_t buf;
    for (uint64_t k = 1; k <= 64; k++) {
        pirr_sim_t s;
        pirr_sim_init(&s, k, &buf);
        const pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
        assert(p);
        const pirr_tile_vals_t *v =
            pirr_world_vals(&s.world, p->base.x, p->base.y);
        if (v && v->temperature >= 10.0f)
            return k;
    }
    assert(0);
    return 0;
}

/* REST recovers fatigue and costs its full time; SLEEP with all needs safe
 * on a mild tile runs the full 8 h and leaves the player alive. */
static void
test_rest_sleep(void) {
    static pirr_world_buffers_t buf;
    pirr_sim_t s;
    pirr_sim_init(&s, mild_seed(), &buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    p->needs.v[PIRR_NEED_FATIGUE] = 0.5f;
    const uint64_t t0 = s.turn;
    assert(pirr_sim_step(&s, PIRR_ACTION_REST) == 0);
    assert(s.turn == t0 + PIRR_COST_REST_S);
    assert(p->needs.v[PIRR_NEED_FATIGUE] > 0.5f);
    p->needs.v[PIRR_NEED_THIRST] = 1.0f;
    p->needs.v[PIRR_NEED_HUNGER] = 1.0f;
    p->needs.v[PIRR_NEED_WARMTH] = 1.0f;
    p->needs.v[PIRR_NEED_FATIGUE] = 0.5f;
    const uint64_t t1 = s.turn;
    assert(pirr_sim_step(&s, PIRR_ACTION_SLEEP) == 0);
    assert(s.turn == t1 + PIRR_COST_SLEEP_S);   /* no P3 reached: full 8 h */
    assert(!p->dead);
    assert(p->needs.v[PIRR_NEED_FATIGUE] > 0.5f);
}

/* SLEEP is cut short when a need reaches P3: the clock advances by less
 * than the nominal 8 h and the need sits at tier 3. */
static void
test_sleep_cuts_at_p3(void) {
    static pirr_world_buffers_t buf;
    pirr_sim_t s;
    pirr_sim_init(&s, mild_seed(), &buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    p->needs.v[PIRR_NEED_THIRST] = 0.16f;   /* tier 2, just above P3 */
    p->needs.v[PIRR_NEED_WARMTH] = 1.0f;
    const uint64_t t0 = s.turn;
    pirr_sim_step(&s, PIRR_ACTION_SLEEP);
    const uint64_t d = s.turn - t0;
    assert(d > 0 && d < PIRR_COST_SLEEP_S);
    assert(pirr_need_tier(p->needs.v[PIRR_NEED_THIRST]) == 3);
    assert(!p->dead);
}

/* Branch bed: a sleep with branches in the pack consumes them and
 * insulates -- on a cold tile the bedded sleeper reaches P3 later. */
static void
test_branch_bed(void) {
    static pirr_world_buffers_t b1, b2;
    const uint64_t seed = mild_seed();
    pirr_sim_t a, b;
    pirr_sim_init(&a, seed, &b1);
    pirr_sim_init(&b, seed, &b2);
    pirr_entity_t *pa = pirr_entity_get(&a.ents, PIRR_PLAYER_ID);
    pirr_entity_t *pb = pirr_entity_get(&b.ents, PIRR_PLAYER_ID);
    assert(pa && pb);
    /* same freezing tile under both players */
    const int ia = rlk_tilemap_index(&a.world.tm, pa->base.x, pa->base.y);
    const int ib = rlk_tilemap_index(&b.world.tm, pb->base.x, pb->base.y);
    b1.vals[ia].temperature = -10.0f;
    b2.vals[ib].temperature = -10.0f;
    pa->needs.v[PIRR_NEED_WARMTH] = pb->needs.v[PIRR_NEED_WARMTH] = 1.0f;
    pa->needs.v[PIRR_NEED_THIRST] = pb->needs.v[PIRR_NEED_THIRST] = 1.0f;
    pa->needs.v[PIRR_NEED_HUNGER] = pb->needs.v[PIRR_NEED_HUNGER] = 1.0f;
    pirr_item_t br[2] = { pirr_item_make(PIRR_ITEM_BRANCH),
                          pirr_item_make(PIRR_ITEM_BRANCH) };
    assert(pirr_entity_add(pa, br, 2) == 2);
    const uint64_t ta = a.turn, tb = b.turn;
    pirr_sim_step(&a, PIRR_ACTION_SLEEP);
    pirr_sim_step(&b, PIRR_ACTION_SLEEP);
    assert(pa->n_inv == 0);                  /* the bed was laid and burned */
    assert(pb->n_inv == 0);
    /* warmth hit P3 under both (that is what cut the sleep), but the bed
     * slowed the decay: the bedded sleeper woke later */
    assert(pirr_need_tier(pa->needs.v[PIRR_NEED_WARMTH]) == 3);
    assert(pirr_need_tier(pb->needs.v[PIRR_NEED_WARMTH]) == 3);
    assert(a.turn - ta > b.turn - tb);
}

/* Death by cold: on a freezing tile warmth relaxes to 0 and the entity
 * dies; after death the clock still advances but nothing else changes, and
 * save/load preserves the dead flag and the hash. */
static void
test_death_by_cold(void) {
    static pirr_world_buffers_t b1;
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &b1);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    const int i = rlk_tilemap_index(&s.world.tm, p->base.x, p->base.y);
    b1.vals[i].temperature = -40.0f;
    p->needs.v[PIRR_NEED_WARMTH] = 0.05f;
    p->needs.v[PIRR_NEED_THIRST] = 1.0f;
    p->needs.v[PIRR_NEED_HUNGER] = 1.0f;
    int died = 0;
    for (int k = 0; k < 100 && !died; k++) {
        pirr_sim_step(&s, PIRR_ACTION_WAIT);
        died = p->dead;
    }
    assert(died);
    assert(p->dead_cause == PIRR_DEATH_COLD);
    assert(p->needs.v[PIRR_NEED_WARMTH] <= 0.0f);
    const uint64_t h_dead = pirr_sim_hash(&s);
    const uint64_t t0 = s.turn;
    assert(pirr_sim_step(&s, MOVE(1, 0)) == 0);   /* dead: no move */
    assert(s.turn == t0 + PIRR_COST_MOVE_S);      /* but the clock runs */
    assert(pirr_sim_hash(&s) != h_dead);           /* clock is folded */
}

/* First seed in 1..64 whose spawn is (want=1) or is not (want=0) next to
 * water. */
static uint64_t
water_seed(int want) {
    static pirr_world_buffers_t buf;
    for (uint64_t k = 1; k <= 64; k++) {
        pirr_sim_t s;
        pirr_sim_init(&s, k, &buf);
        const pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
        assert(p);
        if (pirr_world_water_adjacent(&s.world, p->base.x, p->base.y) == want)
            return k;
    }
    assert(0);
    return 0;
}

/* CLEAN at a water tile cleans a fresh wound and costs its full time; away
 * from water or with no wound it is blocked but still costs its time. */
static void
test_clean_action(void) {
    static pirr_world_buffers_t buf;
    pirr_sim_t s;
    pirr_sim_init(&s, water_seed(1), &buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    p->wound = (pirr_wound_t){ .state = PIRR_WOUND_FRESH, .severity = 2 };
    const uint64_t t0 = s.turn;
    assert(pirr_sim_step(&s, PIRR_ACTION_CLEAN) == 0);
    assert(s.turn == t0 + PIRR_COST_CLEAN_S);
    assert(p->wound.state == PIRR_WOUND_CLEANED && p->wound.severity == 2);
    pirr_sim_step(&s, PIRR_ACTION_CLEAN);   /* nothing left to clean */
    assert(s.turn == t0 + 2 * PIRR_COST_CLEAN_S);
    assert(p->wound.state == PIRR_WOUND_CLEANED);

    pirr_sim_t d;
    pirr_sim_init(&d, water_seed(0), &buf);
    pirr_entity_t *pd = pirr_entity_get(&d.ents, PIRR_PLAYER_ID);
    assert(pd);
    pd->wound = (pirr_wound_t){ .state = PIRR_WOUND_FRESH, .severity = 1 };
    const uint64_t t1 = d.turn;
    pirr_sim_step(&d, PIRR_ACTION_CLEAN);   /* no water: blocked */
    assert(d.turn == t1 + PIRR_COST_CLEAN_S);
    assert(pd->wound.state == PIRR_WOUND_FRESH);
}

/* CUT on a forest tile without a stone (tool) in the pack rolls a wound at
 * the action's clock value; with a stone, no roll is made. */
static void
test_cut_wound(void) {
    static pirr_world_buffers_t buf;
    for (uint64_t seed = 1; seed <= 512; seed++) {
        pirr_sim_t s;
        pirr_sim_init(&s, seed, &buf);
        pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
        assert(p);
        const rlk_tile_t *t0 = pirr_world_tile(&s.world, p->base.x, p->base.y);
        if (!t0 || t0->kind != PIRR_TILE_FOREST)
            continue;
        /* a clock value at which the no-tool cut roll (pm 20) hits; the
         * roll reads the clock after the cut's own cost */
        uint64_t k = 0;
        for (; k < 100000; k++) {
            pirr_wound_t w = {PIRR_WOUND_NONE, 0};
            pirr_wound_roll(seed,
                            PIRR_CLOCK_START_S + k * PIRR_COST_WAIT_S
                                + PIRR_COST_CUT_S,
                            PIRR_PLAYER_ID, 20, &w);
            if (w.severity > 0)
                break;
        }
        assert(k < 100000);
        for (uint64_t i = 0; i < k; i++)
            pirr_sim_step(&s, PIRR_ACTION_WAIT);
        assert(p->wound.severity == 0);       /* waits never wound */
        pirr_sim_step(&s, PIRR_ACTION_CUT);
        assert(p->wound.severity == 1 && p->wound.state == PIRR_WOUND_FRESH);
        /* same clock, but a stone in the pack: no roll, no wound */
        pirr_sim_t s2;
        pirr_sim_init(&s2, seed, &buf);
        pirr_entity_t *p2 = pirr_entity_get(&s2.ents, PIRR_PLAYER_ID);
        assert(p2);
        pirr_item_t st = pirr_item_make(PIRR_ITEM_STONE);
        assert(pirr_entity_add(p2, &st, 1) == 1);
        for (uint64_t i = 0; i < k; i++)
            pirr_sim_step(&s2, PIRR_ACTION_WAIT);
        pirr_sim_step(&s2, PIRR_ACTION_CUT);
        assert(p2->wound.severity == 0);
        return;
    }
    assert(0);   /* no forest spawn in seeds 1..512 */
}

/* Death by thirst, hunger or exhaustion: a reservoir at 0 kills and records
 * the cause, here on day 1. */
static void
test_death_by_need(int need, uint8_t cause) {
    static pirr_world_buffers_t buf;
    pirr_sim_t s;
    pirr_sim_init(&s, mild_seed(), &buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    p->needs.v[need] = 0.01f;
    int guard = 0;
    while (!p->dead && guard < 100000) {
        pirr_sim_step(&s, PIRR_ACTION_WAIT);
        guard++;
    }
    assert(p->dead);
    assert(p->dead_cause == cause);
    assert(p->needs.v[need] <= 0.0f);
    assert(s.turn / PIRR_SEC_PER_DAY == 0);   /* died on day 1 */
}

/* Death by wound: an infected severity-3 wound worsens during a long sleep
 * and kills. */
static void
test_death_by_wound(void) {
    static pirr_world_buffers_t buf;
    pirr_sim_t s;
    pirr_sim_init(&s, mild_seed(), &buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    p->wound = (pirr_wound_t){ .state = PIRR_WOUND_INFECTED,
                               .severity = PIRR_WOUND_SEV_MAX };
    pirr_sim_step(&s, PIRR_ACTION_SLEEP);   /* a full 8 h: the wound worsens */
    assert(p->dead);
    assert(p->dead_cause == PIRR_DEATH_WOUND);
}

/* Scenario "died on day 1": bouncing east/west without ever resting
 * (seed 1 has an open spawn) exhausts the player before the end of day 1. */
static void
test_death_on_day1(void) {
    static pirr_world_buffers_t buf;
    pirr_sim_t s;
    pirr_sim_init(&s, 1, &buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    int guard = 0;
    while (!p->dead && guard < 100000) {
        pirr_sim_step(&s, MOVE(guard % 2 == 0 ? 1 : -1, 0));
        guard++;
    }
    assert(p->dead);
    assert(p->dead_cause == PIRR_DEATH_EXHAUSTION);
    assert(s.turn / PIRR_SEC_PER_DAY == 0);   /* still day 1 */
}

/* Scenario "3 days survived": with the needs kept up (as drinking, eating
 * and sheltering would), the clock passes the end of day 3 alive. */
static void
test_survive_3_days(void) {
    static pirr_world_buffers_t buf;
    pirr_sim_t s;
    pirr_sim_init(&s, mild_seed(), &buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    while (s.turn < 3 * PIRR_SEC_PER_DAY) {
        for (int k = 0; k < PIRR_NEED_COUNT; k++)
            p->needs.v[k] = 1.0f;
        pirr_sim_step(&s, PIRR_ACTION_WAIT);
    }
    assert(!p->dead);
    assert(p->dead_cause == PIRR_DEATH_NONE);
}

/* Action results: pirr_sim_step records the outcome in last_result and
 * bumps result_seq (once per applied action, NONE excluded); the transient
 * fields never enter the state hash. pirr_context_action mirrors the
 * contextual key: water adjacent > forest underfoot > pickable tile. */
/* Cardinal neighbour offsets (E, W, S, N). */
static const int NB4[4][2] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1} };

static void
test_action_results(void) {
    static pirr_world_buffers_t buf;
    pirr_sim_t s;
    pirr_sim_init(&s, 42, &buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    const int x = p->base.x, y = p->base.y;
    const rlk_tile_t *t0 = pirr_world_tile(&s.world, x, y);
    assert(t0);
    /* Neutralize the 4 neighbours through the diff layer so no water
     * touches the spawn tile (spawn is near water by design). */
    rlk_tile_t dry[4];   /* grass versions, kept dry for the later steps */
    for (int i = 0; i < 4; i++) {
        const rlk_tile_t *nt = pirr_world_tile(&s.world, x + NB4[i][0],
                                               y + NB4[i][1]);
        assert(nt);
        dry[i] = *nt;
        dry[i].kind = PIRR_TILE_GRASS;
        assert(pirr_world_set(&s.world, x + NB4[i][0],
                              y + NB4[i][1], dry[i]) == RLK_OK);
    }
    assert(!pirr_world_water_adjacent(&s.world, x, y));

    /* wait succeeds; NONE is a full no-op (no result, no seq bump) */
    const uint32_t seq0 = s.result_seq;
    pirr_sim_step(&s, PIRR_ACTION_WAIT);
    assert(s.last_result == PIRR_RES_WAIT && s.result_seq == seq0 + 1);
    pirr_sim_step(&s, PIRR_ACTION_NONE);
    assert(s.last_result == PIRR_RES_WAIT && s.result_seq == seq0 + 1);

    /* the transient result fields never enter the state hash */
    const uint64_t h = pirr_sim_hash(&s);
    s.last_result = PIRR_RES_SLEPT;
    s.result_seq += 1000;
    assert(pirr_sim_hash(&s) == h);
    pirr_sim_step(&s, PIRR_ACTION_WAIT);

    /* forest underfoot -> context CUT, cut succeeds, forest becomes grass */
    rlk_tile_t f = *t0;
    f.kind = PIRR_TILE_FOREST;
    assert(pirr_world_set(&s.world, x, y, f) == RLK_OK);
    assert(pirr_context_action(&s, PIRR_PLAYER_ID).kind == PIRR_ACT_CUT);
    pirr_sim_step(&s, PIRR_ACTION_CUT);
    assert(s.last_result == PIRR_RES_CUT);
    assert(pirr_world_tile(&s.world, x, y)->kind == PIRR_TILE_GRASS);

    /* water next to the player wins over the tile underfoot -> DRINK;
     * moving into water is blocked but still costs its time */
    rlk_tile_t w = dry[0];
    w.kind = PIRR_TILE_WATER;
    assert(pirr_world_set(&s.world, x + 1, y, w) == RLK_OK);
    assert(pirr_context_action(&s, PIRR_PLAYER_ID).kind == PIRR_ACT_DRINK);
    const uint64_t t_before = s.turn;
    assert(pirr_sim_step(&s, MOVE(1, 0)) == 0);
    assert(s.last_result == PIRR_RES_MOVE_BLOCKED);
    assert(s.turn == t_before + PIRR_COST_MOVE_S);
    pirr_sim_step(&s, PIRR_ACTION_DRINK);
    assert(s.last_result == PIRR_RES_DRUNK);
    for (int i = 0; i < 4; i++)
        assert(pirr_world_set(&s.world, x + NB4[i][0], y + NB4[i][1],
                              dry[i]) == RLK_OK);
    assert(!pirr_world_water_adjacent(&s.world, x, y));

    /* rock underfoot, no water around -> TAKE; a second take is blocked
     * (the tile is harvested) */
    const rlk_tile_t *t = pirr_world_tile(&s.world, x, y);
    rlk_tile_t r = *t;
    r.kind = PIRR_TILE_ROCK;
    assert(pirr_world_set(&s.world, x, y, r) == RLK_OK);
    assert(pirr_context_action(&s, PIRR_PLAYER_ID).kind == PIRR_ACT_TAKE);
    pirr_sim_step(&s, PIRR_ACTION_TAKE);
    assert(s.last_result == PIRR_RES_TOOK);
    pirr_sim_step(&s, PIRR_ACTION_TAKE);
    assert(s.last_result == PIRR_RES_TAKE_BLOCKED);

    /* blocked cut / eat / clean */
    pirr_sim_step(&s, PIRR_ACTION_CUT);
    assert(s.last_result == PIRR_RES_CUT_BLOCKED);
    pirr_sim_step(&s, (pirr_action_t){ .kind = PIRR_ACT_EAT, .arg = 0 });
    assert(s.last_result == PIRR_RES_EAT_BLOCKED);
    pirr_sim_step(&s, PIRR_ACTION_CLEAN);
    assert(s.last_result == PIRR_RES_CLEAN_BLOCKED);

    /* water underfoot, nothing around -> no contextual action */
    const rlk_tile_t *t2 = pirr_world_tile(&s.world, x, y);
    rlk_tile_t wa = *t2;
    wa.kind = PIRR_TILE_WATER;
    assert(pirr_world_set(&s.world, x, y, wa) == RLK_OK);
    assert(pirr_context_action(&s, PIRR_PLAYER_ID).kind == PIRR_ACT_NONE);
    assert(pirr_context_action(&s, 99).kind == PIRR_ACT_NONE);
}

int
main(void) {
    test_sim_determinism();
    test_action_costs();
    test_sim_clock();
    test_sim_check_step();
    test_sim_invariants_direct();
    test_sim_none_noop();
    test_sim_move_enterable_only();
    test_sim_long_walk_seams();
    test_sim_long_walk_deterministic();
    test_sim_spawn_enterable();
    test_act_kind_name();
    test_action_log_parse();
    test_action_log_format_roundtrip();
    test_action_log_fork();
    test_action_log_load();
    test_action_log_load_path();
    test_sim_place_marks_tile();
    test_sim_save_load_roundtrip();
    test_sim_load_rejects_bad_needs();
    test_rest_sleep();
    test_sleep_cuts_at_p3();
    test_branch_bed();
    test_death_by_cold();
    test_clean_action();
    test_cut_wound();
    test_death_by_need(PIRR_NEED_THIRST, PIRR_DEATH_THIRST);
    test_death_by_need(PIRR_NEED_HUNGER, PIRR_DEATH_HUNGER);
    test_death_by_need(PIRR_NEED_FATIGUE, PIRR_DEATH_EXHAUSTION);
    test_death_by_wound();
    test_death_on_day1();
    test_survive_3_days();
    test_action_results();
    return 0;
}
