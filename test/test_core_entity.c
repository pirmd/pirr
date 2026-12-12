/* Entity/needs tests: tiers, drain, cascades, wounds, second entity. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pirr.h"

#define MOVE(dx_, dy_) ((pirr_action_t){ .kind = PIRR_ACT_MOVE, \
                                          .dx = (int8_t)(dx_), .dy = (int8_t)(dy_) })

static pirr_world_buffers_t wbuf;

/* Tier thresholds: P0 >= 0.70, P1 >= 0.40, P2 >= 0.15, P3 below. */
static void
test_need_tier(void) {
    assert(pirr_need_tier(1.0f) == 0);
    assert(pirr_need_tier(0.70f) == 0);
    assert(pirr_need_tier(0.69f) == 1);
    assert(pirr_need_tier(0.40f) == 1);
    assert(pirr_need_tier(0.39f) == 2);
    assert(pirr_need_tier(0.15f) == 2);
    assert(pirr_need_tier(0.14f) == 3);
    assert(pirr_need_tier(0.0f) == 3);
}

/* A fresh entity starts full (tier P0 on every need), unwounded. */
static void
test_entity_init_full(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 7, &wbuf);
    const pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p && p->wound.severity == 0 &&
           p->wound.state == PIRR_WOUND_NONE);
    assert(p->dead == 0 && p->dead_cause == PIRR_DEATH_NONE);
    for (int k = 0; k < PIRR_NEED_COUNT; k++) {
        assert(p->needs.v[k] == 1.0f);
        assert(pirr_need_tier(p->needs.v[k]) == 0);
    }
}

/* Over long waits the draining needs decrease monotonically, stay in
 * [0,1], their tier never decreases, and thirst reaches P3 (20000 waits
 * = 200000 s > 0.85 * 2.5 days even at the slowest drain). */
static void
test_needs_drain_and_tiers(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 7, &wbuf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    int prev_tier = 0;
    for (int i = 0; i < 20000; i++) {
        float before[PIRR_NEED_COUNT];
        memcpy(before, p->needs.v, sizeof before);
        pirr_sim_step(&s, PIRR_ACTION_WAIT);
        for (int k = 0; k < PIRR_NEED_COUNT; k++) {
            assert(p->needs.v[k] >= 0.0f && p->needs.v[k] <= 1.0f);
            if (k != PIRR_NEED_WARMTH)
                assert(p->needs.v[k] <= before[k]);
        }
        const int t = pirr_need_tier(p->needs.v[PIRR_NEED_THIRST]);
        assert(t >= prev_tier);
        prev_tier = t;
    }
    assert(prev_tier == 3);
}

/* The needs live on the entity type, not on the player: a second entity
 * pushed in debug drains too, and the hash folds its needs. */
static void
test_second_entity_drains(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 7, &wbuf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    const int id = pirr_entity_push(&s.ents, p->base.x + 1, p->base.y);
    assert(id == 1);
    pirr_entity_t *e2 = pirr_entity_get(&s.ents, id);
    assert(e2 && e2->needs.v[PIRR_NEED_THIRST] == 1.0f);
    for (int i = 0; i < 1000; i++)
        pirr_sim_step(&s, PIRR_ACTION_WAIT);
    assert(e2->needs.v[PIRR_NEED_THIRST] < 1.0f);
    assert(e2->needs.v[PIRR_NEED_FATIGUE] < 1.0f);
    assert(s.ents.n == 2);
    const uint64_t h0 = pirr_sim_hash(&s);
    e2->needs.v[PIRR_NEED_THIRST] = 0.5f;
    assert(pirr_sim_hash(&s) != h0);
}

/* The bed insulates the sleeper only: a second entity ages identically
 * whether the player sleeps in a bed or bare -- the player's cover bonus
 * never reaches the neighbour. */
static void
test_bed_is_private(void) {
    static pirr_world_buffers_t b1, b2;
    pirr_sim_t a, b;
    pirr_sim_init(&a, 7, &b1);
    pirr_sim_init(&b, 7, &b2);
    pirr_entity_t *pa = pirr_entity_get(&a.ents, PIRR_PLAYER_ID);
    pirr_entity_t *pb = pirr_entity_get(&b.ents, PIRR_PLAYER_ID);
    assert(pa && pb);
    const int ida = pirr_entity_push(&a.ents, pa->base.x + 1, pa->base.y);
    const int idb = pirr_entity_push(&b.ents, pb->base.x + 1, pb->base.y);
    pirr_entity_t *ea = pirr_entity_get(&a.ents, ida);
    pirr_entity_t *eb = pirr_entity_get(&b.ents, idb);
    assert(ea && eb);
    /* warm tile under the sleepers so the cut below is thirst-driven and
     * lands on the same step in both sims; cold tile under the
     * neighbours, where the bonus would show on warmth */
    const int ipa = rlk_tilemap_index(&a.world.tm, pa->base.x, pa->base.y);
    const int ipb = rlk_tilemap_index(&b.world.tm, pb->base.x, pb->base.y);
    const int iea = rlk_tilemap_index(&a.world.tm, pa->base.x + 1, pa->base.y);
    const int ieb = rlk_tilemap_index(&b.world.tm, pb->base.x + 1, pb->base.y);
    b1.vals[ipa].temperature = 25.0f;
    b2.vals[ipb].temperature = 25.0f;
    b1.vals[iea].temperature = -10.0f;
    b2.vals[ieb].temperature = -10.0f;
    pa->needs.v[PIRR_NEED_THIRST] = 0.1505f;  /* the sleep cuts at P3, fast */
    pb->needs.v[PIRR_NEED_THIRST] = 0.1505f;
    pirr_item_t br[2] = { pirr_item_make(PIRR_ITEM_BRANCH),
                          pirr_item_make(PIRR_ITEM_BRANCH) };
    assert(pirr_entity_add(pa, br, 2) == 2);
    const uint64_t ta = a.turn, tb = b.turn;
    pirr_sim_step(&a, PIRR_ACTION_SLEEP);
    pirr_sim_step(&b, PIRR_ACTION_SLEEP);
    const uint64_t da = a.turn - ta, db = b.turn - tb;
    assert(da > 0 && da < PIRR_COST_SLEEP_S);   /* cut at thirst P3 */
    assert(da == db);
    assert(pa->n_inv == 0);     /* the bed was laid */
    assert(ea->needs.v[PIRR_NEED_WARMTH] < 1.0f);   /* the cold bit */
    for (int k = 0; k < PIRR_NEED_COUNT; k++)
        assert(ea->needs.v[k] == eb->needs.v[k]);
}

/* Wound roll: deterministic, bounded by 3, reopens the wound on a hit,
 * and it does hit at pm=30 (~3%). */
static void
test_wound_roll(void) {
    pirr_wound_t a = {PIRR_WOUND_NONE, 0}, b = {PIRR_WOUND_NONE, 0};
    for (uint64_t seed = 1; seed <= 64; seed++)
        for (uint64_t turn = 0; turn < 100; turn += 7) {
            pirr_wound_roll(seed, turn, 0, 30, &a);
            pirr_wound_roll(seed, turn, 0, 30, &b);
            assert(a.severity == b.severity && a.state == b.state);
        }
    int hits = 0;
    pirr_wound_t w = {PIRR_WOUND_NONE, 0};
    for (uint64_t turn = 0; turn < 1000; turn++) {
        const uint8_t prev = w.severity;
        pirr_wound_roll(42, turn, 0, 30, &w);
        if (w.severity > prev) {
            hits++;
            assert(w.state == PIRR_WOUND_FRESH);
        }
    }
    assert(hits > 0 && hits < 100);
    w = (pirr_wound_t){PIRR_WOUND_CLEANED, PIRR_WOUND_SEV_MAX};
    for (uint64_t turn = 0; turn < 10000; turn++)
        pirr_wound_roll(1, turn, 0, 1000, &w);   /* pm 1000: always hits */
    assert(w.severity == PIRR_WOUND_SEV_MAX &&
           w.state == PIRR_WOUND_FRESH);
}

/* Wound progression: fresh -> infected, infected worsens and is mortal at
 * severity 3, cleaned + resting heals back to none; deterministic. */
static void
test_wound_update(void) {
    pirr_wound_t a = {PIRR_WOUND_FRESH, 2}, b = {PIRR_WOUND_FRESH, 2};
    for (uint64_t turn = 0; turn < 50; turn++) {
        pirr_wound_update(&a, 7, turn, 0, 3600, 0);
        pirr_wound_update(&b, 7, turn, 0, 3600, 0);
        assert(a.severity == b.severity && a.state == b.state);
    }
    /* a fresh wound turns infected within a day of hourly rolls */
    int infected = 0;
    for (uint64_t turn = 0; turn < 100 && !infected; turn++) {
        pirr_wound_t probe = {PIRR_WOUND_FRESH, 2};
        pirr_wound_update(&probe, 42, turn, 0, 3600, 0);
        infected = probe.state == PIRR_WOUND_INFECTED;
    }
    assert(infected);
    /* mortal: an infected wound at the severity cap over a long span */
    pirr_wound_t m = {PIRR_WOUND_INFECTED, PIRR_WOUND_SEV_MAX};
    assert(pirr_wound_update(&m, 42, 0, 0, 28800, 0) == PIRR_DEATH_WOUND);
    /* below 3 it worsens step by step until the mortal hit */
    pirr_wound_t g = {PIRR_WOUND_INFECTED, 1};
    uint8_t c = PIRR_DEATH_NONE;
    for (uint64_t turn = 0; turn < 100 && c == PIRR_DEATH_NONE; turn++)
        c = pirr_wound_update(&g, 42, turn, 0, 28800, 0);
    assert(c == PIRR_DEATH_WOUND && g.severity <= 3);
    /* healing: cleaned, resting -> severity drops to 0, back to none */
    pirr_wound_t h = {PIRR_WOUND_CLEANED, 2};
    for (uint64_t turn = 0; turn < 100 && h.severity > 0; turn++)
        pirr_wound_update(&h, 42, turn, 0, 28800, 1);
    assert(h.severity == 0 && h.state == PIRR_WOUND_NONE);
    /* no healing while fresh */
    pirr_wound_t d = {PIRR_WOUND_FRESH, 2};
    for (uint64_t turn = 0; turn < 100; turn++)
        pirr_wound_update(&d, 42, turn, 0, 28800, 1);
    assert(d.severity >= 2);
}

/* Display names: exact per value, "unknown" outside the enum. */
static void
test_death_cause_name(void) {
    assert(strcmp(pirr_death_cause_name(PIRR_DEATH_NONE), "none") == 0);
    assert(strcmp(pirr_death_cause_name(PIRR_DEATH_COLD), "cold") == 0);
    assert(strcmp(pirr_death_cause_name(PIRR_DEATH_THIRST), "thirst") == 0);
    assert(strcmp(pirr_death_cause_name(PIRR_DEATH_HUNGER), "hunger") == 0);
    assert(strcmp(pirr_death_cause_name(PIRR_DEATH_EXHAUSTION),
                  "exhaustion") == 0);
    assert(strcmp(pirr_death_cause_name(PIRR_DEATH_WOUND), "wound") == 0);
    assert(strcmp(pirr_death_cause_name(PIRR_DEATH_COUNT), "unknown") == 0);
    assert(strcmp(pirr_death_cause_name(255), "unknown") == 0);
}

static void
test_need_name(void) {
    assert(strcmp(pirr_need_name(PIRR_NEED_THIRST), "thirst") == 0);
    assert(strcmp(pirr_need_name(PIRR_NEED_HUNGER), "hunger") == 0);
    assert(strcmp(pirr_need_name(PIRR_NEED_WARMTH), "warmth") == 0);
    assert(strcmp(pirr_need_name(PIRR_NEED_FATIGUE), "fatigue") == 0);
    assert(strcmp(pirr_need_name(PIRR_NEED_COUNT), "unknown") == 0);
    assert(strcmp(pirr_need_name(-1), "unknown") == 0);
}

static void
test_wound_state_name(void) {
    assert(strcmp(pirr_wound_state_name(PIRR_WOUND_NONE), "none") == 0);
    assert(strcmp(pirr_wound_state_name(PIRR_WOUND_FRESH), "fresh") == 0);
    assert(strcmp(pirr_wound_state_name(PIRR_WOUND_CLEANED), "cleaned") == 0);
    assert(strcmp(pirr_wound_state_name(PIRR_WOUND_INFECTED),
                  "infected") == 0);
    assert(strcmp(pirr_wound_state_name(PIRR_WOUND_COUNT), "unknown") == 0);
    assert(strcmp(pirr_wound_state_name(255), "unknown") == 0);
}

/* Cascades: a wound bleeds (thirst drains faster) and tires; an infected
 * wound drains more than a clean one of the same severity. */
static void
test_wound_bleeds(void) {
    pirr_needs_t plain = { .v = { 1, 1, 1, 1 } };
    pirr_needs_t hurt  = { .v = { 1, 1, 1, 1 } };
    pirr_needs_t inf   = { .v = { 1, 1, 1, 1 } };
    pirr_wound_t w0 = {PIRR_WOUND_NONE, 0}, w2 = {PIRR_WOUND_FRESH, 2},
                 w2i = {PIRR_WOUND_INFECTED, 2};
    const pirr_tile_vals_t neutral = { .temperature = 15.0f,
                                       .humidity = 0.5f };
    pirr_needs_ctx_t ctx = { .tile = &neutral, .active = 0, .resting = 0,
                             .load01 = 0.0f, .cover_bonus = 0.0f };
    pirr_needs_update(&plain, &w0, 3600, &ctx);
    pirr_needs_update(&hurt, &w2, 3600, &ctx);
    pirr_needs_update(&inf, &w2i, 3600, &ctx);
    assert(hurt.v[PIRR_NEED_THIRST] < plain.v[PIRR_NEED_THIRST]);
    assert(hurt.v[PIRR_NEED_FATIGUE] < plain.v[PIRR_NEED_FATIGUE]);
    assert(inf.v[PIRR_NEED_THIRST] < hurt.v[PIRR_NEED_THIRST]);
    assert(inf.v[PIRR_NEED_FATIGUE] < hurt.v[PIRR_NEED_FATIGUE]);
}

/* A heavy pack tires a moving entity faster (load01 = mass / limit). */
static void
test_load_tires(void) {
    pirr_needs_t light = { .v = { 1, 1, 1, 1 } };
    pirr_needs_t heavy = { .v = { 1, 1, 1, 1 } };
    const pirr_tile_vals_t neutral = { .temperature = 15.0f,
                                       .humidity = 0.5f };
    pirr_needs_ctx_t ctx = { .tile = &neutral, .active = 1, .resting = 0,
                             .load01 = 0.0f, .cover_bonus = 0.0f };
    pirr_wound_t w0 = {PIRR_WOUND_NONE, 0};
    pirr_needs_update(&light, &w0, 3600, &ctx);
    ctx.load01 = 1.0f;
    pirr_needs_update(&heavy, &w0, 3600, &ctx);
    assert(heavy.v[PIRR_NEED_FATIGUE] < light.v[PIRR_NEED_FATIGUE]);
    /* load only matters when moving */
    pirr_needs_t idle0 = { .v = { 1, 1, 1, 1 } };
    pirr_needs_t idle1 = { .v = { 1, 1, 1, 1 } };
    ctx.active = 0;
    ctx.load01 = 0.0f;
    pirr_needs_update(&idle0, &w0, 3600, &ctx);
    ctx.load01 = 1.0f;
    pirr_needs_update(&idle1, &w0, 3600, &ctx);
    assert(idle1.v[PIRR_NEED_FATIGUE] == idle0.v[PIRR_NEED_FATIGUE]);
}

/* Resting recovers fatigue and halves the thirst/hunger drains; warmth
 * relaxes toward a negative equilibrium on a freezing tile (no lower
 * clamp: that is how the cold kills). */
static void
test_resting_and_cold(void) {
    pirr_needs_t n = { .v = { 0.5f, 0.5f, 0.5f, 0.2f } };
    pirr_tile_vals_t cold = { .altitude = 0.0f, .humidity = 0.5f,
                              .temperature = -40.0f, .fertility = 0.5f,
                              .cover = 0.0f };
    pirr_needs_ctx_t ctx = { .tile = &cold, .active = 0, .resting = 1,
                             .load01 = 0.0f, .cover_bonus = 0.0f };
    pirr_wound_t w0 = {PIRR_WOUND_NONE, 0};
    const float thirst0 = n.v[PIRR_NEED_THIRST];
    const float fat0 = n.v[PIRR_NEED_FATIGUE];
    pirr_needs_update(&n, &w0, 3600, &ctx);
    assert(n.v[PIRR_NEED_FATIGUE] > fat0);            /* recovered */
    pirr_needs_t ref = { .v = { 0.5f, 0.5f, 0.5f, 0.2f } };
    pirr_needs_ctx_t idle = { .tile = &cold, .active = 0, .resting = 0,
                              .load01 = 0.0f, .cover_bonus = 0.0f };
    pirr_needs_update(&ref, &w0, 3600, &idle);
    assert(n.v[PIRR_NEED_THIRST] > ref.v[PIRR_NEED_THIRST]);  /* halved */
    assert(n.v[PIRR_NEED_WARMTH] < ref.v[PIRR_NEED_WARMTH] + 1e-6f);
    /* long enough on the freezing tile: warmth relaxes to (clamped) 0 */
    for (int i = 0; i < 2000; i++)
        pirr_needs_update(&n, &w0, 3600, &ctx);
    assert(n.v[PIRR_NEED_WARMTH] <= 0.0f);
    (void)thirst0;
}

/* Risky move: only when fatigued (tier >= 2), on wet or rough ground. */
static void
test_move_risky(void) {
    pirr_needs_t n = { .v = { 1, 1, 1, 1 } };
    pirr_tile_vals_t v = { .altitude = 500, .humidity = 0.9f,
                           .temperature = 15, .fertility = 0.5f,
                           .cover = 0.5f };
    assert(pirr_move_risky(&n, &v, 0) == 0);   /* not fatigued */
    n.v[PIRR_NEED_FATIGUE] = 0.10f;            /* P3 */
    assert(pirr_move_risky(&n, &v, 0) == 1);   /* wet */
    v.humidity = 0.1f;
    assert(pirr_move_risky(&n, &v, 0) == 0);
    assert(pirr_move_risky(&n, &v, 1) == 1);   /* rough */
}

/* Integration: on a wet spawn, a forced-exhaustion player gets wounded
 * by walking (3% per risky move, hundreds of moves here). */
static void
test_wound_on_risky_move(void) {
    for (uint64_t seed = 1; seed <= 512; seed++) {
        pirr_sim_t s;
        pirr_sim_init(&s, seed, &wbuf);
        pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
        const pirr_tile_vals_t *v =
            pirr_world_vals(&s.world, p->base.x, p->base.y);
        if (!v || v->humidity < 0.7f)
            continue;
        p->needs.v[PIRR_NEED_FATIGUE] = 0.05f;   /* force P3 */
        int wounded = 0;
        for (int i = 0; i < 1000 && !wounded; i++) {
            pirr_sim_step(&s, MOVE(1, 0));
            pirr_sim_step(&s, MOVE(-1, 0));
            wounded = p->wound.severity > 0;
        }
        assert(wounded);
        assert(p->wound.severity <= 3);
        return;
    }
    assert(0);   /* no wet spawn in seeds 1..512 */
}

/* Bounds over many seeds and mixed actions: needs in [0,1], wound <= 3. */
static void
test_needs_bounds_many_seeds(void) {
    static const pirr_action_t acts[] = {
        PIRR_ACTION_WAIT, PIRR_ACTION_PLACE,
        MOVE(1, 0), MOVE(0, 1), MOVE(-1, 0), MOVE(0, -1),
    };
    for (uint64_t seed = 1; seed <= 256; seed++) {
        pirr_sim_t s;
        pirr_sim_init(&s, seed, &wbuf);
        for (int i = 0; i < 256; i++) {
            pirr_sim_step(&s, acts[i % 6]);
            const pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
            assert(p->wound.severity <= 3 &&
                   p->wound.state < PIRR_WOUND_COUNT);
            assert(p->dead <= 1 && p->dead_cause < PIRR_DEATH_COUNT);
            for (int k = 0; k < PIRR_NEED_COUNT; k++)
                assert(p->needs.v[k] >= 0.0f && p->needs.v[k] <= 1.0f);
        }
    }
}

int
main(void) {
    test_need_tier();
    test_entity_init_full();
    test_needs_drain_and_tiers();
    test_second_entity_drains();
    test_bed_is_private();
    test_wound_roll();
    test_wound_update();
    test_death_cause_name();
    test_need_name();
    test_wound_state_name();
    test_wound_bleeds();
    test_load_tires();
    test_move_risky();
    test_wound_on_risky_move();
    test_needs_bounds_many_seeds();
    test_resting_and_cold();
    printf("test_core_entity OK\n");
    return 0;
}
