/* Items and forage actions: yield, take, cut, drink, eat, pack limit. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "pirr.h"

#define N_TILES (PIRR_WINDOW_W * PIRR_WINDOW_H)

static rlk_tile_t       tile_buf[N_TILES];
static pirr_tile_vals_t vals_buf[N_TILES];
static pirr_chunk_rec_t sum_buf[PIRR_SUM_CAP];

/* Force the tile under the player to a type (a diff, like the game does),
 * so a test does not depend on the spawn surroundings. */
static void
force_tile_type(pirr_sim_t *s, uint8_t type) {
    pirr_entity_t *p = pirr_entity_get(&s->ents, PIRR_PLAYER_ID);
    assert(p);
    rlk_tile_t *t = pirr_world_tile(&s->world, p->base.x, p->base.y);
    assert(t);
    rlk_tile_t m = *t;
    m.type = type;
    assert(pirr_world_set(&s->world, p->base.x, p->base.y, m) == RLK_OK);
}

/* Item templates: berries are edible and light, branch and stone are not. */
static void
test_item_templates(void) {
    pirr_item_t b = pirr_item_make(PIRR_ITEM_BERRY);
    assert(b.kind == PIRR_ITEM_BERRY && b.nutrition > 0.0f &&
           b.mass_kg > 0.0f);
    assert(pirr_item_make(PIRR_ITEM_BRANCH).nutrition == 0.0f);
    assert(pirr_item_make(PIRR_ITEM_STONE).nutrition == 0.0f);
    assert(strcmp(pirr_item_name(PIRR_ITEM_BERRY), "berries") == 0);
    assert(strcmp(pirr_item_name(PIRR_ITEM_BRANCH), "branch") == 0);
    assert(strcmp(pirr_item_name(PIRR_ITEM_STONE), "stone") == 0);
}

/* Yield is a pure function of (seed, tile): same tile -> same items, and
 * a harvested tile yields nothing. Rock yields stones, forest yields
 * nothing through take (cut fells it). */
static void
test_tile_yield(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 7, tile_buf, vals_buf, sum_buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    force_tile_type(&s, PIRR_TILE_ROCK);
    pirr_item_t y1[PIRR_INV_CAP], y2[PIRR_INV_CAP];
    const int n1 = pirr_tile_yield(&s.world, p->base.x, p->base.y,
                                   y1, PIRR_INV_CAP);
    const int n2 = pirr_tile_yield(&s.world, p->base.x, p->base.y,
                                   y2, PIRR_INV_CAP);
    assert(n1 >= 1 && n1 == n2);
    assert(memcmp(y1, y2, (size_t)n1 * sizeof(pirr_item_t)) == 0);
    for (int i = 0; i < n1; i++)
        assert(y1[i].kind == PIRR_ITEM_STONE);
    /* a harvested tile yields nothing */
    rlk_tile_t *t = pirr_world_tile(&s.world, p->base.x, p->base.y);
    rlk_tile_t h = *t;
    h.flags |= PIRR_TILE_FLAG_HARVESTED;
    assert(pirr_world_set(&s.world, p->base.x, p->base.y, h) == RLK_OK);
    assert(pirr_tile_yield(&s.world, p->base.x, p->base.y,
                           y1, PIRR_INV_CAP) == 0);
    /* forest yields branches through fell, not through take */
    force_tile_type(&s, PIRR_TILE_FOREST);
    assert(pirr_tile_yield(&s.world, p->base.x, p->base.y,
                           y1, PIRR_INV_CAP) == 0);
    const int nf = pirr_tile_fell(&s.world, p->base.x, p->base.y,
                                  y1, PIRR_INV_CAP);
    assert(nf >= 1);
    for (int i = 0; i < nf; i++)
        assert(y1[i].kind == PIRR_ITEM_BRANCH);
    /* not a forest: nothing to fell */
    force_tile_type(&s, PIRR_TILE_GRASS);
    assert(pirr_tile_fell(&s.world, p->base.x, p->base.y,
                          y1, PIRR_INV_CAP) == 0);
}

/* TAKE picks up everything on the tile, marks it harvested, costs its
 * time, and folds the items into the hash. A second take finds nothing. */
static void
test_take_action(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 7, tile_buf, vals_buf, sum_buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    force_tile_type(&s, PIRR_TILE_ROCK);
    pirr_item_t y[PIRR_INV_CAP];
    const int expect = pirr_tile_yield(&s.world, p->base.x, p->base.y,
                                       y, PIRR_INV_CAP);
    assert(expect >= 1);
    const uint64_t h0 = pirr_sim_hash(&s);
    assert(pirr_sim_apply(&s, PIRR_ACTION_TAKE) == 0);   /* not a move */
    assert(s.turn == PIRR_CLOCK_START_S + PIRR_COST_TAKE_S);
    assert(p->inv_n == expect);
    assert(pirr_entity_mass(p) > 0.0f);
    assert(pirr_sim_hash(&s) != h0);
    const rlk_tile_t *t = pirr_world_tile(&s.world, p->base.x, p->base.y);
    assert(t && (t->flags & PIRR_TILE_FLAG_HARVESTED));
    /* harvested: a second take adds nothing but still costs its time */
    assert(pirr_sim_apply(&s, PIRR_ACTION_TAKE) == 0);
    assert(p->inv_n == expect);
    assert(s.turn == PIRR_CLOCK_START_S + 2 * PIRR_COST_TAKE_S);
}

/* CUT on a forest tile fells it to grass (window + single-tile eval) and
 * yields the branches; on other tiles it does nothing. */
static void
test_cut_action(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 7, tile_buf, vals_buf, sum_buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    force_tile_type(&s, PIRR_TILE_FOREST);
    pirr_item_t y[PIRR_INV_CAP];
    const int expect = pirr_tile_fell(&s.world, p->base.x, p->base.y,
                                      y, PIRR_INV_CAP);
    assert(expect >= 1);
    assert(pirr_sim_apply(&s, PIRR_ACTION_CUT) == 0);
    assert(s.turn == PIRR_CLOCK_START_S + PIRR_COST_CUT_S);
    assert(p->inv_n == expect);
    const rlk_tile_t *t = pirr_world_tile(&s.world, p->base.x, p->base.y);
    assert(t && t->type == PIRR_TILE_GRASS);
    rlk_tile_t single;
    rlk_world_tile(&s.world.rw, p->base.x, p->base.y, &single);
    assert(single.type == PIRR_TILE_GRASS);
    /* already grass: cut does nothing but costs */
    assert(pirr_sim_apply(&s, PIRR_ACTION_CUT) == 0);
    assert(p->inv_n == expect);
    assert(s.turn == PIRR_CLOCK_START_S + 2 * PIRR_COST_CUT_S);
}

/* DRINK restores thirst only next to water; either way it costs 60 s. */
static void
test_drink_action(void) {
    /* find a seed whose spawn has no adjacent water */
    pirr_sim_t s;
    int found = 0;
    for (uint64_t seed = 1; seed <= 64 && !found; seed++) {
        pirr_sim_init(&s, seed, tile_buf, vals_buf, sum_buf);
        const pirr_entity_t *p0 = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
        if (!pirr_tile_water_adjacent(&s.world, p0->base.x, p0->base.y))
            found = 1;
    }
    assert(found);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    p->needs.v[PIRR_NEED_THIRST] = 0.5f;
    assert(pirr_sim_apply(&s, PIRR_ACTION_DRINK) == 0);
    assert(s.turn == PIRR_CLOCK_START_S + PIRR_COST_DRINK_S);
    /* no water: only the 60 s drain, no restore */
    assert(p->needs.v[PIRR_NEED_THIRST] < 0.5f);
    assert(p->needs.v[PIRR_NEED_THIRST] > 0.4f);
    /* wet case: put water next to the player */
    rlk_tile_t *t = pirr_world_tile(&s.world, p->base.x + 1, p->base.y);
    assert(t);
    rlk_tile_t w = *t;
    w.type = PIRR_TILE_WATER;
    assert(pirr_world_set(&s.world, p->base.x + 1, p->base.y, w) == RLK_OK);
    assert(pirr_tile_water_adjacent(&s.world, p->base.x, p->base.y) == 1);
    p->needs.v[PIRR_NEED_THIRST] = 0.5f;
    assert(pirr_sim_apply(&s, PIRR_ACTION_DRINK) == 0);
    assert(p->needs.v[PIRR_NEED_THIRST] > 0.9f);   /* restored, clamped at 1 */
}

/* EAT eats an edible item by index: hunger rises by its nutrition, the
 * item leaves the pack. Bad index / inedible item: nothing, still costs. */
static void
test_eat_action(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 7, tile_buf, vals_buf, sum_buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    const pirr_item_t b = pirr_item_make(PIRR_ITEM_BERRY);
    const pirr_item_t st = pirr_item_make(PIRR_ITEM_STONE);
    assert(pirr_entity_add(p, &st, 1) == 1);
    assert(pirr_entity_add(p, &b, 1) == 1);
    assert(p->inv_n == 2 && p->inv[0].kind == PIRR_ITEM_STONE &&
           p->inv[1].kind == PIRR_ITEM_BERRY);
    p->needs.v[PIRR_NEED_HUNGER] = 0.3f;
    /* eat the inedible stone: no restore (only the 300 s drain), costs */
    assert(pirr_sim_apply(&s, (pirr_action_t){ .kind = PIRR_ACT_EAT,
                                               .arg = 0 }) == 0);
    assert(s.turn == PIRR_CLOCK_START_S + PIRR_COST_EAT_S);
    assert(p->needs.v[PIRR_NEED_HUNGER] < 0.3f &&
           p->needs.v[PIRR_NEED_HUNGER] > 0.29f && p->inv_n == 2);
    /* eat the berries at index 1: hunger restored by the nutrition */
    assert(pirr_sim_apply(&s, (pirr_action_t){ .kind = PIRR_ACT_EAT,
                                               .arg = 1 }) == 0);
    assert(p->needs.v[PIRR_NEED_HUNGER] > 0.4f);
    assert(p->inv_n == 1 && p->inv[0].kind == PIRR_ITEM_STONE);
    /* out of range: no-op */
    assert(pirr_sim_apply(&s, (pirr_action_t){ .kind = PIRR_ACT_EAT,
                                               .arg = 9 }) == 0);
    assert(p->inv_n == 1);
    assert(s.turn == PIRR_CLOCK_START_S + 3 * PIRR_COST_EAT_S);
}

/* Pack limit: mass over PIRR_CARRY_LIMIT_KG is refused, all or nothing. */
static void
test_pack_limit(void) {
    pirr_sim_t s;
    pirr_sim_init(&s, 7, tile_buf, vals_buf, sum_buf);
    pirr_entity_t *p = pirr_entity_get(&s.ents, PIRR_PLAYER_ID);
    assert(p);
    const pirr_item_t st = pirr_item_make(PIRR_ITEM_STONE);   /* 2 kg */
    int added = 0;
    while (pirr_entity_add(p, &st, 1) == 1)
        added++;
    assert(added >= 1);
    assert(pirr_entity_mass(p) <= PIRR_CARRY_LIMIT_KG);
    assert(pirr_entity_mass(p) + st.mass_kg > PIRR_CARRY_LIMIT_KG);
    /* a full pack blocks a whole take */
    force_tile_type(&s, PIRR_TILE_ROCK);
    pirr_item_t y[PIRR_INV_CAP];
    const int n = pirr_tile_yield(&s.world, p->base.x, p->base.y,
                                  y, PIRR_INV_CAP);
    assert(n >= 1);
    const int before = p->inv_n;
    pirr_sim_apply(&s, PIRR_ACTION_TAKE);
    assert(p->inv_n == before);   /* nothing fit: not harvested either */
    const rlk_tile_t *t = pirr_world_tile(&s.world, p->base.x, p->base.y);
    assert(t && !(t->flags & PIRR_TILE_FLAG_HARVESTED));
}

/* Save/load roundtrip carries the inventory (save format v4). */
static void
test_save_load_inventory(void) {
    static rlk_tile_t t2[N_TILES];
    static pirr_tile_vals_t v2[N_TILES];
    static pirr_chunk_rec_t sb2[PIRR_SUM_CAP];
    pirr_sim_t a, b;
    pirr_sim_init(&a, 42, tile_buf, vals_buf, sum_buf);
    pirr_entity_t *p = pirr_entity_get(&a.ents, PIRR_PLAYER_ID);
    assert(p);
    force_tile_type(&a, PIRR_TILE_ROCK);
    pirr_sim_apply(&a, PIRR_ACTION_TAKE);
    assert(p->inv_n >= 1);
    pirr_sim_apply(&a, PIRR_ACTION_DRINK);
    pirr_sim_apply(&a, PIRR_ACTION_CUT);
    const uint64_t h = pirr_sim_hash(&a);

    FILE *f = tmpfile();
    assert(f);
    assert(pirr_sim_save(&a, f) == RLK_OK);
    pirr_sim_init(&b, 42, t2, v2, sb2);
    rewind(f);
    assert(pirr_sim_load(&b, f) == RLK_OK);
    fclose(f);
    assert(pirr_sim_hash(&b) == h);
    const pirr_entity_t *pb = pirr_entity_get(&b.ents, PIRR_PLAYER_ID);
    assert(pb && pb->inv_n == p->inv_n);
    assert(memcmp(pb->inv, p->inv,
                  (size_t)p->inv_n * sizeof(pirr_item_t)) == 0);
}

int
main(void) {
    test_item_templates();
    test_tile_yield();
    test_take_action();
    test_cut_action();
    test_drink_action();
    test_eat_action();
    test_pack_limit();
    test_save_load_inventory();
    printf("test_core_items OK\n");
    return 0;
}
