#include <assert.h>
#include <string.h>

#include "pirr.h"

/* Same seed -> identical tiles and identical continuous values. */
static void
test_world_same_seed_identical(void) {
    static rlk_tile_t t1[PIRR_WORLD_W * PIRR_WORLD_H], t2[PIRR_WORLD_W * PIRR_WORLD_H];
    static pirr_tile_vals_t v1[PIRR_WORLD_W * PIRR_WORLD_H], v2[PIRR_WORLD_W * PIRR_WORLD_H];
    pirr_world_t a, b;
    pirr_world_init(&a, 42, t1, v1);
    pirr_world_init(&b, 42, t2, v2);
    assert(memcmp(t1, t2, sizeof(t1)) == 0);
    assert(memcmp(v1, v2, sizeof(v1)) == 0);
}

/* Different seed -> different world. */
static void
test_world_different_seed_different(void) {
    static rlk_tile_t t1[PIRR_WORLD_W * PIRR_WORLD_H], t3[PIRR_WORLD_W * PIRR_WORLD_H];
    static pirr_tile_vals_t v1[PIRR_WORLD_W * PIRR_WORLD_H], v3[PIRR_WORLD_W * PIRR_WORLD_H];
    pirr_world_t a, c;
    pirr_world_init(&a, 42, t1, v1);
    pirr_world_init(&c, 43, t3, v3);
    assert(memcmp(t1, t3, sizeof(t1)) != 0);
}

/* Purity: tile values are a pure function of (seed, wx, wy) -- generating
 * another seed in between must not perturb a re-init of the first. */
static void
test_world_reinit_same_seed_reproduces(void) {
    static rlk_tile_t t1[PIRR_WORLD_W * PIRR_WORLD_H], t3[PIRR_WORLD_W * PIRR_WORLD_H];
    static rlk_tile_t t4[PIRR_WORLD_W * PIRR_WORLD_H];
    static pirr_tile_vals_t v1[PIRR_WORLD_W * PIRR_WORLD_H], v3[PIRR_WORLD_W * PIRR_WORLD_H];
    static pirr_tile_vals_t v4[PIRR_WORLD_W * PIRR_WORLD_H];
    pirr_world_t a, c, d;
    pirr_world_init(&a, 42, t1, v1);
    pirr_world_init(&c, 43, t3, v3);
    pirr_world_init(&d, 42, t4, v4);
    assert(memcmp(t1, t4, sizeof(t1)) == 0);
    assert(memcmp(v1, v4, sizeof(v1)) == 0);
}

/* Tile types in range; continuous values in their documented ranges. */
static void
test_world_types_and_value_ranges(void) {
    static rlk_tile_t t1[PIRR_WORLD_W * PIRR_WORLD_H];
    static pirr_tile_vals_t v1[PIRR_WORLD_W * PIRR_WORLD_H];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1);
    for (int i = 0; i < PIRR_WORLD_W * PIRR_WORLD_H; i++) {
        assert(t1[i].type < PIRR_TILE_COUNT);
        assert(v1[i].altitude >= 0.0f && v1[i].altitude <= 1200.0f);
        assert(v1[i].humidity >= 0.0f && v1[i].humidity <= 1.0f);
        assert(v1[i].temperature > -60.0f && v1[i].temperature < 60.0f);
        assert(v1[i].fertility >= 0.0f && v1[i].fertility <= 1.0f);
        assert(v1[i].cover >= 0.0f && v1[i].cover <= 1.0f);
    }
}

/* Non-degenerate: values actually vary across the map. */
static void
test_world_values_vary(void) {
    static rlk_tile_t t1[PIRR_WORLD_W * PIRR_WORLD_H];
    static pirr_tile_vals_t v1[PIRR_WORLD_W * PIRR_WORLD_H];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1);
    int varies = 0;
    for (int i = 1; i < PIRR_WORLD_W * PIRR_WORLD_H; i++) {
        if (v1[i].altitude != v1[0].altitude || v1[i].humidity != v1[0].humidity) {
            varies = 1;
            break;
        }
    }
    assert(varies);
}

/* Accessor bounds: NULL outside the map, exact pointer inside. */
static void
test_world_accessor_bounds(void) {
    static rlk_tile_t t1[PIRR_WORLD_W * PIRR_WORLD_H];
    static pirr_tile_vals_t v1[PIRR_WORLD_W * PIRR_WORLD_H];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1);
    assert(pirr_world_vals(&a, -1, 0) == NULL);
    assert(pirr_world_vals(&a, 0, PIRR_WORLD_H) == NULL);
    assert(pirr_world_vals(&a, 0, 0) == &v1[0]);
    assert(pirr_world_vals(&a, PIRR_WORLD_W - 1, PIRR_WORLD_H - 1) ==
           &v1[PIRR_WORLD_W * PIRR_WORLD_H - 1]);
    assert(pirr_world_tile(&a, -1, 0) == NULL);
    assert(pirr_world_tile(&a, 0, PIRR_WORLD_H) == NULL);
    assert(pirr_world_tile(&a, 0, 0) == &t1[0]);
    assert(pirr_world_tile(&a, PIRR_WORLD_W - 1, PIRR_WORLD_H - 1) ==
           &t1[PIRR_WORLD_W * PIRR_WORLD_H - 1]);
}

int
main(void) {
    test_world_same_seed_identical();
    test_world_different_seed_different();
    test_world_reinit_same_seed_reproduces();
    test_world_types_and_value_ranges();
    test_world_values_vary();
    test_world_accessor_bounds();
    return 0;
}
