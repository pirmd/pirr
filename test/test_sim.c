#include <assert.h>
#include <stddef.h>
#include <string.h>

#include "pirr.h"

#define N_TILES (PIRR_WINDOW_W * PIRR_WINDOW_H)
#define MOVE(dx_, dy_) ((pirr_action_t){ PIRR_ACT_MOVE, (dx_), (dy_) })

static const pirr_action_t script[] = {
    MOVE(1, 0), MOVE(1, 0), MOVE(1, 0), MOVE(0, 1), MOVE(0, 1),
    PIRR_ACTION_WAIT, MOVE(-1, 0), MOVE(0, -1), MOVE(0, 1),
};

/* Same seed + same action log -> same state hash. */
static void
test_sim_determinism(void) {
    static rlk_tile_t t1[N_TILES], t2[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v2[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP], sb2[PIRR_SUM_CAP];
    pirr_sim_t s1, s2;
    pirr_sim_init(&s1, 7, t1, v1, sb1);
    pirr_sim_init(&s2, 7, t2, v2, sb2);
    assert(pirr_sim_hash(&s1) == pirr_sim_hash(&s2));
    for (size_t i = 0; i < sizeof(script) / sizeof(script[0]); i++) {
        pirr_sim_apply(&s1, script[i]);
        pirr_sim_apply(&s2, script[i]);
    }
    assert(pirr_sim_hash(&s1) == pirr_sim_hash(&s2));
}

/* Clock: one action = one turn. */
static void
test_sim_clock(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    pirr_sim_t s;
    pirr_sim_init(&s, 7, t1, v1, sb1);
    for (size_t i = 0; i < sizeof(script) / sizeof(script[0]); i++)
        pirr_sim_apply(&s, script[i]);
    assert(s.turn == sizeof(script) / sizeof(script[0]));
}

/* PIRR_ACT_NONE is the zero value and a no-op: no move, no clock advance,
 * hash unchanged. */
static void
test_sim_none_noop(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    pirr_sim_t s;
    pirr_sim_init(&s, 7, t1, v1, sb1);
    assert(PIRR_ACT_NONE == 0);
    assert(((pirr_action_t){0}).kind == PIRR_ACT_NONE);
    uint64_t h0 = pirr_sim_hash(&s);
    assert(pirr_sim_apply(&s, PIRR_ACTION_NONE) == 0);
    assert(s.turn == 0);
    assert(pirr_sim_hash(&s) == h0);
}

/* Movement consistency: a MOVE succeeds iff the target tile is inside the
 * loaded window and enterable (water blocks); the clock advances either
 * way. */
static void
test_sim_move_enterable_only(void) {
    static const int8_t dirs[4][2] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1} };
    for (int d = 0; d < 4; d++) {
        static rlk_tile_t t1[N_TILES];
        static pirr_tile_vals_t v1[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
        pirr_sim_t s;
        pirr_sim_init(&s, 7, t1, v1, sb1);
        rlk_entity_t *p = rlk_entity_get(&s.ents, PIRR_PLAYER_ID);
        assert(p);
        const int nx = p->x + dirs[d][0], ny = p->y + dirs[d][1];
        const rlk_tile_t *t = pirr_world_tile(&s.world, nx, ny);
        const int expect = (t && pirr_tile_enterable(t->type)) ? 1 : 0;
        int r = pirr_sim_apply(&s, MOVE(dirs[d][0], dirs[d][1]));
        assert(r == expect);
        assert(s.turn == 1);
        if (expect) {
            assert(p->x == nx && p->y == ny);
        }
    }
}

/* Long straight walk (seed 205 walks west across several chunks): no
 * crash, the player always stays inside the loaded window, window tiles
 * stay seam-coherent, the window slides with the player, and blocked
 * moves still cost a turn. */
static void
test_sim_long_walk_seams(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    pirr_sim_t s;
    pirr_sim_init(&s, 205, t1, v1, sb1);
    const int win_cx0 = s.world.win_cx;
    int moved = 0;
    for (int i = 0; i < 300; i++) {
        moved += pirr_sim_apply(&s, MOVE(-1, 0));
        const rlk_entity_t *p = &s.ents.ents[PIRR_PLAYER_ID];
        assert(rlk_tilemap_get(&s.world.tm, p->x, p->y) != NULL);
        if (i % 64 == 63) {
            /* seam spot check: window tile == single-tile world eval */
            rlk_tile_t single;
            rlk_world_tile(&s.world.rw, p->x, p->y, &single);
            assert(memcmp(pirr_world_tile(&s.world, p->x, p->y),
                          &single, sizeof(single)) == 0);
        }
    }
    assert(s.turn == 300);
    assert(moved >= 2 * PIRR_CHUNK);          /* crossed chunk boundaries */
    assert(s.world.win_cx < win_cx0);         /* the window slid west */
}

/* Determinism of the long walk: same seed + same log -> same hash. */
static void
test_sim_long_walk_deterministic(void) {
    static rlk_tile_t t1[N_TILES], t2[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v2[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP], sb2[PIRR_SUM_CAP];
    pirr_sim_t s1, s2;
    pirr_sim_init(&s1, 42, t1, v1, sb1);
    pirr_sim_init(&s2, 42, t2, v2, sb2);
    for (int i = 0; i < 500; i++) {
        pirr_action_t a = (i % 3 == 0) ? MOVE(0, 1) : MOVE(1, 0);
        pirr_sim_apply(&s1, a);
        pirr_sim_apply(&s2, a);
    }
    assert(pirr_sim_hash(&s1) == pirr_sim_hash(&s2));
}

/* Journal parsing. */
static void
test_sim_journal_parse(void) {
    pirr_action_t a;
    assert(pirr_action_parse("move N\n", &a) == 1);
    assert(a.kind == PIRR_ACT_MOVE && a.dx == 0 && a.dy == -1);
    assert(pirr_action_parse("move E", &a) == 1 && a.dx == 1 && a.dy == 0);
    assert(pirr_action_parse("wait", &a) == 1 && a.kind == PIRR_ACT_WAIT);
    assert(pirr_action_parse("  wait  \n", &a) == 1);
    assert(pirr_action_parse("# comment\n", &a) == 0);
    assert(pirr_action_parse("\n", &a) == 0);
    assert(pirr_action_parse("jump", &a) == -1);
    assert(pirr_action_parse("move X", &a) == -1);
    assert(pirr_action_parse("move", &a) == -1);
    assert(pirr_action_check_header("pirr-journal v2\n") == 1);
    assert(pirr_action_check_header("pirr-journal v1\n") == 0);
    assert(pirr_action_check_header("move N") == 0);
}

/* Spawn invariant: over many seeds the player never starts on water and
 * always stands inside the loaded window. */
static void
test_sim_spawn_enterable(void) {
    static rlk_tile_t tb[N_TILES];
    static pirr_tile_vals_t vb[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    for (uint64_t s = 0; s < 256; s++) {
        pirr_sim_t sim;
        pirr_sim_init(&sim, s, tb, vb, sb1);
        const rlk_entity_t *p = &sim.ents.ents[PIRR_PLAYER_ID];
        const rlk_tile_t *t = rlk_tilemap_get(&sim.world.tm, p->x, p->y);
        assert(t && pirr_tile_enterable(t->type));
    }
}

int
main(void) {
    test_sim_determinism();
    test_sim_clock();
    test_sim_none_noop();
    test_sim_move_enterable_only();
    test_sim_long_walk_seams();
    test_sim_long_walk_deterministic();
    test_sim_spawn_enterable();
    test_sim_journal_parse();
    return 0;
}
