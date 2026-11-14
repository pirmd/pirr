#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pirr.h"

#define N_TILES (PIRR_WINDOW_W * PIRR_WINDOW_H)

/* Same seed -> identical window tiles and identical continuous values. */
static void
test_world_same_seed_identical(void) {
    static rlk_tile_t t1[N_TILES], t2[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v2[N_TILES];
    pirr_world_t a, b;
    pirr_world_init(&a, 42, t1, v1);
    pirr_world_init(&b, 42, t2, v2);
    assert(memcmp(t1, t2, sizeof(t1)) == 0);
    assert(memcmp(v1, v2, sizeof(v1)) == 0);
}

/* Different seed -> different world. */
static void
test_world_different_seed_different(void) {
    static rlk_tile_t t1[N_TILES], t3[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v3[N_TILES];
    pirr_world_t a, c;
    pirr_world_init(&a, 42, t1, v1);
    pirr_world_init(&c, 43, t3, v3);
    assert(memcmp(t1, t3, sizeof(t1)) != 0);
}

/* Purity: tile values are a pure function of (seed, wx, wy) -- generating
 * another seed in between must not perturb a re-init of the first. */
static void
test_world_reinit_same_seed_reproduces(void) {
    static rlk_tile_t t1[N_TILES], t3[N_TILES], t4[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v3[N_TILES], v4[N_TILES];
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
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1);
    for (int i = 0; i < N_TILES; i++) {
        assert(t1[i].type < PIRR_TILE_COUNT);
        assert(v1[i].altitude >= 0.0f && v1[i].altitude <= PIRR_ALT_SCALE_M);
        assert(v1[i].humidity >= 0.0f && v1[i].humidity <= 1.0f);
        assert(v1[i].temperature > -60.0f && v1[i].temperature < 60.0f);
        assert(v1[i].fertility >= 0.0f && v1[i].fertility <= 1.0f);
        assert(v1[i].cover >= 0.0f && v1[i].cover <= 1.0f);
    }
}

/* Non-degenerate: values actually vary across the window. */
static void
test_world_values_vary(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1);
    int varies = 0;
    for (int i = 1; i < N_TILES; i++) {
        if (v1[i].altitude != v1[0].altitude || v1[i].humidity != v1[0].humidity) {
            varies = 1;
            break;
        }
    }
    assert(varies);
}

/* Accessor bounds: NULL outside the loaded window, exact pointer inside. */
static void
test_world_accessor_bounds(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1);
    const int ox = a.tm.origin_x, oy = a.tm.origin_y;
    assert(pirr_world_vals(&a, ox - 1, oy) == NULL);
    assert(pirr_world_vals(&a, ox, oy - 1) == NULL);
    assert(pirr_world_vals(&a, ox + PIRR_WINDOW_W, oy) == NULL);
    assert(pirr_world_vals(&a, ox, oy) == &v1[0]);
    assert(pirr_world_vals(&a, ox + PIRR_WINDOW_W - 1, oy + PIRR_WINDOW_H - 1) ==
           &v1[N_TILES - 1]);
    assert(pirr_world_tile(&a, ox - 1, oy) == NULL);
    assert(pirr_world_tile(&a, ox, oy + PIRR_WINDOW_H) == NULL);
    assert(pirr_world_tile(&a, ox, oy) == &t1[0]);
    assert(pirr_world_tile(&a, ox + PIRR_WINDOW_W - 1, oy + PIRR_WINDOW_H - 1) ==
           &t1[N_TILES - 1]);
}

/* Seam coherence: every loaded window tile is exactly the single-tile
 * evaluation of the chunked world -- no artefact at chunk or window
 * borders. Also, the macro layer (field slot 0 = altitude) agrees with the
 * fine vals. */
static void
test_world_window_matches_single_tile_eval(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1);
    for (int ly = 0; ly < PIRR_WINDOW_H; ly++)
        for (int lx = 0; lx < PIRR_WINDOW_W; lx++) {
            const int wx = a.tm.origin_x + lx, wy = a.tm.origin_y + ly;
            rlk_tile_t single;
            rlk_world_tile(&a.rw, wx, wy, &single);
            const rlk_tile_t *t = pirr_world_tile(&a, wx, wy);
            assert(t && memcmp(t, &single, sizeof(single)) == 0);
            const pirr_tile_vals_t *v = pirr_world_vals(&a, wx, wy);
            assert(v);
            assert(fabsf(rlk_world_field(&a.rw, 0, wx, wy) * PIRR_ALT_SCALE_M
                         - v->altitude) < 1e-3f);
        }
}

/* Sliding window: syncing far away regenerates a window whose tiles still
 * match single-tile evaluation (seams), wherever the window lands. */
static void
test_world_sync_far_windows_coherent(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    static const int spots[4][2] = { {1000, 1000}, {-5000, 777}, {32, -32}, {-97, 65} };
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1);
    for (int s = 0; s < 4; s++) {
        pirr_world_sync(&a, spots[s][0], spots[s][1]);
        assert(rlk_tilemap_get(&a.tm, spots[s][0], spots[s][1]) != NULL);
        for (int i = 0; i < N_TILES; i += 97) {   /* sparse spot check */
            const int wx = a.tm.origin_x + i % PIRR_WINDOW_W;
            const int wy = a.tm.origin_y + i / PIRR_WINDOW_W;
            rlk_tile_t single;
            rlk_world_tile(&a.rw, wx, wy, &single);
            assert(memcmp(&a.tm.tiles[i], &single, sizeof(single)) == 0);
        }
    }
}

/* Spawn over many seeds: found, on enterable land, with water nearby. */
static void
test_world_spawn_plausible(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    for (uint64_t s = 0; s < 256; s++) {
        pirr_world_t a;
        pirr_world_init(&a, s, t1, v1);
        int sx, sy;
        assert(pirr_world_spawn(&a, &sx, &sy) == 1);
        rlk_tile_t t;
        rlk_world_tile(&a.rw, sx, sy, &t);
        assert(pirr_tile_enterable(t.type));
        int water_near = 0;
        for (int dy = -4; dy <= 4 && !water_near; dy++)
            for (int dx = -4; dx <= 4; dx++) {
                rlk_tile_t nt;
                rlk_world_tile(&a.rw, sx + dx, sy + dy, &nt);
                if (nt.type == PIRR_TILE_WATER) {
                    water_near = 1;
                    break;
                }
            }
        assert(water_near);
    }
}

/* Traces: pirr_world_set records a diff, updates the loaded window tile
 * immediately and is visible to single-tile evaluation. Setting the same
 * tile twice replaces the diff (ndiffs does not grow); setting outside
 * the window only records the diff. */
static void
test_world_set_applies_everywhere(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1);
    const int mx = a.tm.origin_x + PIRR_WINDOW_W / 2;
    const int my = a.tm.origin_y + PIRR_WINDOW_H / 2;

    rlk_tile_t orig = *pirr_world_tile(&a, mx, my);
    rlk_tile_t m1 = orig; m1.type = (uint8_t)((orig.type + 1) % PIRR_TILE_COUNT);
    rlk_tile_t m2 = orig; m2.type = (uint8_t)((orig.type + 2) % PIRR_TILE_COUNT);
    assert(memcmp(&m1, &orig, sizeof(orig)) != 0);
    assert(memcmp(&m2, &m1, sizeof(m1)) != 0);

    assert(pirr_world_set(&a, mx, my, m1) == RLK_OK);
    assert(a.rw.ndiffs == 1);
    assert(memcmp(pirr_world_tile(&a, mx, my), &m1, sizeof(m1)) == 0);
    rlk_tile_t single;
    rlk_world_tile(&a.rw, mx, my, &single);
    assert(memcmp(&single, &m1, sizeof(m1)) == 0);

    /* Re-set on the same tile: replaces the diff, the list does not grow. */
    assert(pirr_world_set(&a, mx, my, m2) == RLK_OK);
    assert(a.rw.ndiffs == 1);
    assert(memcmp(pirr_world_tile(&a, mx, my), &m2, sizeof(m2)) == 0);

    /* Outside the window: recorded, window untouched, no crash. */
    const int fx = a.tm.origin_x - 5, fy = a.tm.origin_y - 5;
    assert(pirr_world_tile(&a, fx, fy) == NULL);
    assert(pirr_world_set(&a, fx, fy, m1) == RLK_OK);
    assert(a.rw.ndiffs == 2);
    rlk_world_tile(&a.rw, fx, fy, &single);
    assert(memcmp(&single, &m1, sizeof(m1)) == 0);
}

/* Save/load: a marker posed in one world is found after save + load into
 * a fresh world of the same seed, and every other window tile is exactly
 * the pure regeneration. A save from another seed is rejected. */
static void
test_world_save_load_roundtrip(void) {
    static rlk_tile_t t1[N_TILES], t2[N_TILES], t3[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v2[N_TILES], v3[N_TILES];
    pirr_world_t a, b, c;
    pirr_world_init(&a, 42, t1, v1);
    pirr_world_init(&b, 42, t2, v2);
    const int mx = a.tm.origin_x + PIRR_WINDOW_W / 2;
    const int my = a.tm.origin_y + PIRR_WINDOW_H / 2;

    rlk_tile_t orig = *pirr_world_tile(&a, mx, my);
    rlk_tile_t marker = orig;
    marker.type = (uint8_t)((orig.type + 1) % PIRR_TILE_COUNT);
    assert(pirr_world_set(&a, mx, my, marker) == RLK_OK);

    FILE *f = tmpfile();
    assert(f);
    assert(pirr_world_save(&a, f) == RLK_OK);

    /* Fresh world, same seed: the marker tile is still the pure one. */
    assert(memcmp(pirr_world_tile(&b, mx, my), &orig, sizeof(orig)) == 0);
    rewind(f);
    assert(pirr_world_load(&b, f) == RLK_OK);
    /* Found after reload: in the window and in single-tile evaluation. */
    assert(memcmp(pirr_world_tile(&b, mx, my), &marker, sizeof(marker)) == 0);
    rlk_tile_t single;
    rlk_world_tile(&b.rw, mx, my, &single);
    assert(memcmp(&single, &marker, sizeof(marker)) == 0);
    /* Everywhere else the window is the pure regeneration: A and B match,
     * and the diffs never touch the continuous vals. */
    assert(memcmp(t1, t2, sizeof(t1)) == 0);
    assert(memcmp(v1, v2, sizeof(v1)) == 0);

    /* A save from another seed is rejected, the diff list stays empty. */
    pirr_world_init(&c, 43, t3, v3);
    rewind(f);
    assert(pirr_world_load(&c, f) == RLK_E_INVALID);
    assert(c.rw.ndiffs == 0);
    fclose(f);
}

int
main(void) {
    test_world_same_seed_identical();
    test_world_different_seed_different();
    test_world_reinit_same_seed_reproduces();
    test_world_types_and_value_ranges();
    test_world_values_vary();
    test_world_accessor_bounds();
    test_world_window_matches_single_tile_eval();
    test_world_sync_far_windows_coherent();
    test_world_spawn_plausible();
    test_world_set_applies_everywhere();
    test_world_save_load_roundtrip();
    return 0;
}
