#include <assert.h>
#include <stddef.h>
#include <string.h>

#include "pirr.h"

#define N_TILES (PIRR_WINDOW_W * PIRR_WINDOW_H)
#define MOVE(dx_, dy_) ((pirr_action_t){ .kind = PIRR_ACT_MOVE, \
                                          .dx = (int8_t)(dx_), .dy = (int8_t)(dy_) })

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

/* Action costs in seconds: move 2, wait 10, place 10, drink 60, take 10,
 * cut 240, eat 300, rest 600, sleep 28800 (8 h max), none 0. */
static void
test_action_costs(void) {
    assert(PIRR_COST_MOVE_S == 2 && PIRR_COST_WAIT_S == 10 &&
           PIRR_COST_PLACE_S == 10 && PIRR_COST_DRINK_S == 60 &&
           PIRR_COST_TAKE_S == 10 && PIRR_COST_CUT_S == 240 &&
           PIRR_COST_EAT_S == 300 && PIRR_COST_REST_S == 600 &&
           PIRR_COST_SLEEP_S == 28800);
    assert(pirr_action_cost(PIRR_ACT_MOVE) == PIRR_COST_MOVE_S);
    assert(pirr_action_cost(PIRR_ACT_WAIT) == PIRR_COST_WAIT_S);
    assert(pirr_action_cost(PIRR_ACT_PLACE) == PIRR_COST_PLACE_S);
    assert(pirr_action_cost(PIRR_ACT_DRINK) == PIRR_COST_DRINK_S);
    assert(pirr_action_cost(PIRR_ACT_TAKE) == PIRR_COST_TAKE_S);
    assert(pirr_action_cost(PIRR_ACT_CUT) == PIRR_COST_CUT_S);
    assert(pirr_action_cost(PIRR_ACT_EAT) == PIRR_COST_EAT_S);
    assert(pirr_action_cost(PIRR_ACT_REST) == PIRR_COST_REST_S);
    assert(pirr_action_cost(PIRR_ACT_SLEEP) == PIRR_COST_SLEEP_S);
    assert(pirr_action_cost(PIRR_ACT_NONE) == 0);
}

/* Clock in seconds: starts at J1 08:00, and the sum of the applied action
 * costs equals the clock advance. */
static void
test_sim_clock(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    pirr_sim_t s;
    pirr_sim_init(&s, 7, t1, v1, sb1);
    assert(s.turn == PIRR_CLOCK_START_S);
    uint64_t cost_sum = 0;
    for (size_t i = 0; i < sizeof(script) / sizeof(script[0]); i++) {
        cost_sum += pirr_action_cost(script[i].kind);
        pirr_sim_apply(&s, script[i]);
        assert(s.turn == PIRR_CLOCK_START_S + cost_sum);
    }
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
    assert(s.turn == PIRR_CLOCK_START_S);
    assert(pirr_sim_hash(&s) == h0);
}

/* Movement consistency: a MOVE succeeds iff the target tile is inside the
 * loaded window and enterable (water blocks); the clock advances by the
 * move cost either way. */
static void
test_sim_move_enterable_only(void) {
    static const int8_t dirs[4][2] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1} };
    for (int d = 0; d < 4; d++) {
        static rlk_tile_t t1[N_TILES];
        static pirr_tile_vals_t v1[N_TILES];
        static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
        pirr_sim_t s;
        pirr_sim_init(&s, 7, t1, v1, sb1);
        pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
        assert(p);
        const int nx = p->base.x + dirs[d][0], ny = p->base.y + dirs[d][1];
        const rlk_tile_t *t = pirr_world_tile(&s.world, nx, ny);
        const int expect = (t && pirr_tile_enterable(t->type)) ? 1 : 0;
        int r = pirr_sim_apply(&s, MOVE(dirs[d][0], dirs[d][1]));
        assert(r == expect);
        assert(s.turn == PIRR_CLOCK_START_S + PIRR_COST_MOVE_S);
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
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    pirr_sim_t s;
    pirr_sim_init(&s, 205, t1, v1, sb1);
    const int win_cx0 = s.world.win_cx;
    int moved = 0;
    for (int i = 0; i < 300; i++) {
        moved += pirr_sim_apply(&s, MOVE(-1, 0));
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
    assert(pirr_action_parse("place\n", &a) == 1 && a.kind == PIRR_ACT_PLACE);
    assert(pirr_action_parse("place x", &a) == -1);
    assert(pirr_action_parse("wait x", &a) == -1);
    assert(pirr_action_parse("jump", &a) == -1);
    assert(pirr_action_parse("move X", &a) == -1);
    assert(pirr_action_parse("move N junk", &a) == -1);
    assert(pirr_action_parse("move", &a) == -1);
    assert(pirr_action_parse("drink\n", &a) == 1 && a.kind == PIRR_ACT_DRINK);
    assert(pirr_action_parse("take", &a) == 1 && a.kind == PIRR_ACT_TAKE);
    assert(pirr_action_parse("cut", &a) == 1 && a.kind == PIRR_ACT_CUT);
    assert(pirr_action_parse("eat 0\n", &a) == 1 && a.kind == PIRR_ACT_EAT &&
           a.arg == 0);
    assert(pirr_action_parse("eat 12", &a) == 1 && a.arg == 12);
    assert(pirr_action_parse("eat", &a) == -1);
    assert(pirr_action_parse("eat x", &a) == -1);
    assert(pirr_action_parse("eat 256", &a) == -1);
    assert(pirr_action_parse("eat 1 x", &a) == -1);
    assert(pirr_action_parse("drink x", &a) == -1);
    assert(pirr_action_parse("rest\n", &a) == 1 && a.kind == PIRR_ACT_REST);
    assert(pirr_action_parse("sleep\n", &a) == 1 && a.kind == PIRR_ACT_SLEEP);
    assert(pirr_action_parse("sleep x", &a) == -1);
    assert(pirr_action_parse("rest 1", &a) == -1);
    assert(pirr_action_check_header("pirr-journal v6\n") == 1);
    assert(pirr_action_check_header("pirr-journal v5\n") == 0);
    assert(pirr_action_check_header("move N") == 0);
}

/* PLACE poses a marker on the player's tile: the flag is set in the loaded
 * window and in single-tile evaluation (the trace), the terrain type is
 * unchanged, the action costs its time on the clock and is not a move, and
 * the state hash changes. Deterministic across two sims. */
static void
test_sim_place_marks_tile(void) {
    static rlk_tile_t t1[N_TILES], t2[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v2[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP], sb2[PIRR_SUM_CAP];
    pirr_sim_t s1, s2;
    pirr_sim_init(&s1, 7, t1, v1, sb1);
    pirr_sim_init(&s2, 7, t2, v2, sb2);
    pirr_entity_t *p = pirr_entity_get(&s1.ents, PIRR_PLAYER_ID);
    assert(p);
    const rlk_tile_t *before = pirr_world_tile(&s1.world, p->base.x, p->base.y);
    assert(before && !(before->flags & PIRR_TILE_FLAG_MARKED));
    const uint64_t h0 = pirr_sim_hash(&s1);
    assert(pirr_sim_apply(&s1, PIRR_ACTION_PLACE) == 0);   /* not a move */
    assert(s1.turn == PIRR_CLOCK_START_S + PIRR_COST_PLACE_S);
    assert(pirr_sim_hash(&s1) != h0);
    const rlk_tile_t *t = pirr_world_tile(&s1.world, p->base.x, p->base.y);
    assert(t && (t->flags & PIRR_TILE_FLAG_MARKED));
    assert(t->type == before->type);
    rlk_tile_t single;
    rlk_world_tile(&s1.world.rw, p->base.x, p->base.y, &single);
    assert(single.flags & PIRR_TILE_FLAG_MARKED);
    assert(s1.world.rw.ndiffs == 1);
    pirr_sim_apply(&s2, PIRR_ACTION_PLACE);
    assert(pirr_sim_hash(&s1) == pirr_sim_hash(&s2));
}

/* Sim save/load: a save holds the whole state (clock, entities, world with
 * traces); loading it into a fresh same-seed sim preserves the state hash
 * and the posed marker, and re-syncs the window on the player. A save from
 * another seed is rejected. */
static void
test_sim_save_load_roundtrip(void) {
    static rlk_tile_t t1[N_TILES], t2[N_TILES], t3[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v2[N_TILES], v3[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP], sb2[PIRR_SUM_CAP], sb3[PIRR_SUM_CAP];
    pirr_sim_t a, b, c;
    pirr_sim_init(&a, 42, t1, v1, sb1);
    for (size_t i = 0; i < sizeof(script) / sizeof(script[0]); i++)
        pirr_sim_apply(&a, script[i]);
    pirr_sim_apply(&a, PIRR_ACTION_PLACE);
    pirr_entity_t *pa0 = pirr_entity_get(&a.ents, PIRR_PLAYER_ID);
    assert(pa0);
    pa0->dead = 1;   /* the dead flag is saved and folded in the hash */
    const uint64_t h = pirr_sim_hash(&a);

    FILE *f = tmpfile();
    assert(f);
    assert(pirr_sim_save(&a, f) == RLK_OK);

    pirr_sim_init(&b, 42, t2, v2, sb2);
    rewind(f);
    assert(pirr_sim_load(&b, f) == RLK_OK);
    assert(b.turn == a.turn);
    assert(pirr_sim_hash(&b) == h);
    pirr_entity_t *p = pirr_entity_get(&b.ents, PIRR_PLAYER_ID);
    const pirr_entity_t *pa = pirr_entity_get(&a.ents, PIRR_PLAYER_ID);
    assert(p && p->base.x == pa->base.x && p->base.y == pa->base.y);
    /* needs, wound and dead flag survive the roundtrip */
    assert(memcmp(&p->needs, &pa->needs, sizeof p->needs) == 0);
    assert(p->wound == pa->wound);
    assert(p->dead == pa->dead && p->dead == 1);
    assert(pa->needs.v[PIRR_NEED_THIRST] < 1.0f);   /* the script drained it */
    const rlk_tile_t *t = pirr_world_tile(&b.world, p->base.x, p->base.y);
    assert(t && (t->flags & PIRR_TILE_FLAG_MARKED));
    rlk_tile_t single;
    rlk_world_tile(&b.world.rw, p->base.x, p->base.y, &single);
    assert(single.flags & PIRR_TILE_FLAG_MARKED);

    pirr_sim_init(&c, 43, t3, v3, sb3);
    rewind(f);
    assert(pirr_sim_load(&c, f) == RLK_E_INVALID);
    fclose(f);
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
        const pirr_entity_t *p = &sim.ents.ents[PIRR_PLAYER_ID];
        const rlk_tile_t *t = rlk_tilemap_get(&sim.world.tm, p->base.x, p->base.y);
        const int enterable = t && pirr_tile_enterable(t->type);
        assert(enterable);
    }
}

/* Find a seed whose spawn tile is mild (temperature >= 10 deg C). */
static uint64_t
mild_seed(void) {
    static rlk_tile_t tb[N_TILES];
    static pirr_tile_vals_t vb[N_TILES];
    static pirr_chunk_rec_t sb[PIRR_SUM_CAP];
    for (uint64_t k = 1; k <= 64; k++) {
        pirr_sim_t s;
        pirr_sim_init(&s, k, tb, vb, sb);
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
    static rlk_tile_t tb[N_TILES];
    static pirr_tile_vals_t vb[N_TILES];
    static pirr_chunk_rec_t sb[PIRR_SUM_CAP];
    pirr_sim_t s;
    pirr_sim_init(&s, mild_seed(), tb, vb, sb);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    p->needs.v[PIRR_NEED_FATIGUE] = 0.5f;
    const uint64_t t0 = s.turn;
    assert(pirr_sim_apply(&s, PIRR_ACTION_REST) == 0);
    assert(s.turn == t0 + PIRR_COST_REST_S);
    assert(p->needs.v[PIRR_NEED_FATIGUE] > 0.5f);
    p->needs.v[PIRR_NEED_THIRST] = 1.0f;
    p->needs.v[PIRR_NEED_HUNGER] = 1.0f;
    p->needs.v[PIRR_NEED_WARMTH] = 1.0f;
    p->needs.v[PIRR_NEED_FATIGUE] = 0.5f;
    const uint64_t t1 = s.turn;
    assert(pirr_sim_apply(&s, PIRR_ACTION_SLEEP) == 0);
    assert(s.turn == t1 + PIRR_COST_SLEEP_S);   /* no P3 reached: full 8 h */
    assert(!p->dead);
    assert(p->needs.v[PIRR_NEED_FATIGUE] > 0.5f);
}

/* SLEEP is cut short when a need reaches P3: the clock advances by less
 * than the nominal 8 h and the need sits at tier 3. */
static void
test_sleep_cuts_at_p3(void) {
    static rlk_tile_t tb[N_TILES];
    static pirr_tile_vals_t vb[N_TILES];
    static pirr_chunk_rec_t sb[PIRR_SUM_CAP];
    pirr_sim_t s;
    pirr_sim_init(&s, mild_seed(), tb, vb, sb);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    p->needs.v[PIRR_NEED_THIRST] = 0.16f;   /* tier 2, just above P3 */
    p->needs.v[PIRR_NEED_WARMTH] = 1.0f;
    const uint64_t t0 = s.turn;
    pirr_sim_apply(&s, PIRR_ACTION_SLEEP);
    const uint64_t d = s.turn - t0;
    assert(d > 0 && d < PIRR_COST_SLEEP_S);
    assert(pirr_need_tier(p->needs.v[PIRR_NEED_THIRST]) == 3);
    assert(!p->dead);
}

/* Branch bed: a sleep with branches in the pack consumes them and
 * insulates -- on a cold tile the bedded sleeper reaches P3 later. */
static void
test_branch_bed(void) {
    static rlk_tile_t t1[N_TILES], t2[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v2[N_TILES];
    static pirr_chunk_rec_t s1[PIRR_SUM_CAP], s2[PIRR_SUM_CAP];
    const uint64_t seed = mild_seed();
    pirr_sim_t a, b;
    pirr_sim_init(&a, seed, t1, v1, s1);
    pirr_sim_init(&b, seed, t2, v2, s2);
    pirr_entity_t *pa = pirr_entity_get(&a.ents, PIRR_PLAYER_ID);
    pirr_entity_t *pb = pirr_entity_get(&b.ents, PIRR_PLAYER_ID);
    assert(pa && pb);
    /* same freezing tile under both players */
    const int ia = rlk_tilemap_index(&a.world.tm, pa->base.x, pa->base.y);
    const int ib = rlk_tilemap_index(&b.world.tm, pb->base.x, pb->base.y);
    v1[ia].temperature = -10.0f;
    v2[ib].temperature = -10.0f;
    pa->needs.v[PIRR_NEED_WARMTH] = pb->needs.v[PIRR_NEED_WARMTH] = 1.0f;
    pa->needs.v[PIRR_NEED_THIRST] = pb->needs.v[PIRR_NEED_THIRST] = 1.0f;
    pa->needs.v[PIRR_NEED_HUNGER] = pb->needs.v[PIRR_NEED_HUNGER] = 1.0f;
    pirr_item_t br[2] = { pirr_item_make(PIRR_ITEM_BRANCH),
                          pirr_item_make(PIRR_ITEM_BRANCH) };
    assert(pirr_entity_add(pa, br, 2) == 2);
    const uint64_t ta = a.turn, tb = b.turn;
    pirr_sim_apply(&a, PIRR_ACTION_SLEEP);
    pirr_sim_apply(&b, PIRR_ACTION_SLEEP);
    assert(pa->inv_n == 0);                  /* the bed was laid and burned */
    assert(pb->inv_n == 0);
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
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    static pirr_chunk_rec_t sc1[PIRR_SUM_CAP];
    pirr_sim_t s;
    pirr_sim_init(&s, 42, t1, v1, sc1);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    const int i = rlk_tilemap_index(&s.world.tm, p->base.x, p->base.y);
    v1[i].temperature = -40.0f;
    p->needs.v[PIRR_NEED_WARMTH] = 0.05f;
    p->needs.v[PIRR_NEED_THIRST] = 1.0f;
    p->needs.v[PIRR_NEED_HUNGER] = 1.0f;
    int died = 0;
    for (int k = 0; k < 100 && !died; k++) {
        pirr_sim_apply(&s, PIRR_ACTION_WAIT);
        died = p->dead;
    }
    assert(died);
    assert(p->needs.v[PIRR_NEED_WARMTH] <= 0.0f);
    const uint64_t h_dead = pirr_sim_hash(&s);
    const uint64_t t0 = s.turn;
    assert(pirr_sim_apply(&s, MOVE(1, 0)) == 0);   /* dead: no move */
    assert(s.turn == t0 + PIRR_COST_MOVE_S);      /* but the clock runs */
    assert(pirr_sim_hash(&s) != h_dead);           /* clock is folded */
}

int
main(void) {
    test_sim_determinism();
    test_action_costs();
    test_sim_clock();
    test_sim_none_noop();
    test_sim_move_enterable_only();
    test_sim_long_walk_seams();
    test_sim_long_walk_deterministic();
    test_sim_spawn_enterable();
    test_sim_journal_parse();
    test_sim_place_marks_tile();
    test_sim_save_load_roundtrip();
    test_rest_sleep();
    test_sleep_cuts_at_p3();
    test_branch_bed();
    test_death_by_cold();
    return 0;
}
