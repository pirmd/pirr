#include <assert.h>
#include <stddef.h>

#include "pirr.h"

#define MOVE(dx_, dy_) ((pirr_action_t){ PIRR_ACT_MOVE, (dx_), (dy_) })

static const pirr_action_t script[] = {
    MOVE(1, 0), MOVE(1, 0), MOVE(1, 0), MOVE(0, 1), MOVE(0, 1),
    PIRR_ACTION_WAIT, MOVE(-1, 0), MOVE(0, -1), MOVE(0, 1),
};

/* Same seed + same action log -> same state hash. */
static void
test_sim_determinism(void) {
    static rlk_tile_t t1[PIRR_WORLD_W * PIRR_WORLD_H], t2[PIRR_WORLD_W * PIRR_WORLD_H];
    static pirr_tile_vals_t v1[PIRR_WORLD_W * PIRR_WORLD_H], v2[PIRR_WORLD_W * PIRR_WORLD_H];
    pirr_sim_t s1, s2;
    pirr_sim_init(&s1, 7, t1, v1);
    pirr_sim_init(&s2, 7, t2, v2);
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
    static rlk_tile_t t1[PIRR_WORLD_W * PIRR_WORLD_H];
    static pirr_tile_vals_t v1[PIRR_WORLD_W * PIRR_WORLD_H];
    pirr_sim_t s;
    pirr_sim_init(&s, 7, t1, v1);
    for (size_t i = 0; i < sizeof(script) / sizeof(script[0]); i++)
        pirr_sim_apply(&s, script[i]);
    assert(s.turn == sizeof(script) / sizeof(script[0]));
}

/* PIRR_ACT_NONE is the zero value and a no-op: no move, no clock advance,
 * hash unchanged. */
static void
test_sim_none_noop(void) {
    static rlk_tile_t t1[PIRR_WORLD_W * PIRR_WORLD_H];
    static pirr_tile_vals_t v1[PIRR_WORLD_W * PIRR_WORLD_H];
    pirr_sim_t s;
    pirr_sim_init(&s, 7, t1, v1);
    assert(PIRR_ACT_NONE == 0);
    assert(((pirr_action_t){0}).kind == PIRR_ACT_NONE);
    uint64_t h0 = pirr_sim_hash(&s);
    assert(pirr_sim_apply(&s, PIRR_ACTION_NONE) == 0);
    assert(s.turn == 0);
    assert(pirr_sim_hash(&s) == h0);
}

/* Position after the script: centre + (2, +2). */
static void
test_sim_position(void) {
    static rlk_tile_t t1[PIRR_WORLD_W * PIRR_WORLD_H];
    static pirr_tile_vals_t v1[PIRR_WORLD_W * PIRR_WORLD_H];
    pirr_sim_t s;
    pirr_sim_init(&s, 7, t1, v1);
    for (size_t i = 0; i < sizeof(script) / sizeof(script[0]); i++)
        pirr_sim_apply(&s, script[i]);
    rlk_entity_t *p = rlk_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p->x == PIRR_WORLD_W / 2 + 2);
    assert(p->y == PIRR_WORLD_H / 2 + 2);
}

/* Blocked at the west edge: no crash, position clamped at x = 0. */
static void
test_sim_blocked_at_edge(void) {
    static rlk_tile_t t1[PIRR_WORLD_W * PIRR_WORLD_H];
    static pirr_tile_vals_t v1[PIRR_WORLD_W * PIRR_WORLD_H];
    pirr_sim_t s;
    pirr_sim_init(&s, 7, t1, v1);
    for (int i = 0; i < PIRR_WORLD_W; i++)
        pirr_sim_apply(&s, MOVE(-1, 0));
    rlk_entity_t *p = rlk_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p->x == 0);
    assert(rlk_tilemap_get(&s.world.tm, p->x, p->y) != NULL);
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
    assert(pirr_action_check_header("pirr-journal v1\n") == 1);
    assert(pirr_action_check_header("move N") == 0);
}

int
main(void) {
    test_sim_determinism();
    test_sim_clock();
    test_sim_none_noop();
    test_sim_position();
    test_sim_blocked_at_edge();
    test_sim_journal_parse();
    return 0;
}
