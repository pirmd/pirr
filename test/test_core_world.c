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
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP], sb2[PIRR_SUM_CAP];
    pirr_world_t a, b;
    pirr_world_init(&a, 42, t1, v1, sb1);
    pirr_world_init(&b, 42, t2, v2, sb2);
    assert(memcmp(t1, t2, sizeof(t1)) == 0);
    assert(memcmp(v1, v2, sizeof(v1)) == 0);
}

/* Different seed -> different world. */
static void
test_world_different_seed_different(void) {
    static rlk_tile_t t1[N_TILES], t3[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v3[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP], sb3[PIRR_SUM_CAP];
    pirr_world_t a, c;
    pirr_world_init(&a, 42, t1, v1, sb1);
    pirr_world_init(&c, 43, t3, v3, sb3);
    assert(memcmp(t1, t3, sizeof(t1)) != 0);
}

/* Purity: tile values are a pure function of (seed, wx, wy) -- generating
 * another seed in between must not perturb a re-init of the first. */
static void
test_world_reinit_same_seed_reproduces(void) {
    static rlk_tile_t t1[N_TILES], t3[N_TILES], t4[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v3[N_TILES], v4[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP], sb3[PIRR_SUM_CAP], sb4[PIRR_SUM_CAP];
    pirr_world_t a, c, d;
    pirr_world_init(&a, 42, t1, v1, sb1);
    pirr_world_init(&c, 43, t3, v3, sb3);
    pirr_world_init(&d, 42, t4, v4, sb4);
    assert(memcmp(t1, t4, sizeof(t1)) == 0);
    assert(memcmp(v1, v4, sizeof(v1)) == 0);
}

/* Tile types in range; continuous values in their documented ranges. */
static void
test_world_types_and_value_ranges(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1, sb1);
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
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1, sb1);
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
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1, sb1);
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
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1, sb1);
    for (int ly = 0; ly < PIRR_WINDOW_H; ly++)
        for (int lx = 0; lx < PIRR_WINDOW_W; lx++) {
            const int wx = a.tm.origin_x + lx, wy = a.tm.origin_y + ly;
            rlk_tile_t single;
            rlk_world_tile(&a.rw, wx, wy, &single);
            const rlk_tile_t *t = pirr_world_tile(&a, wx, wy);
            const int same = t && memcmp(t, &single, sizeof(single)) == 0;
            assert(same);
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
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    static const int spots[4][2] = { {1000, 1000}, {-5000, 777}, {32, -32}, {-97, 65} };
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1, sb1);
    for (int s = 0; s < 4; s++) {
        pirr_world_sync(&a, spots[s][0], spots[s][1], (uint64_t)(s + 1));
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

/* Sliding window one chunk at a time (the partial-fill path, plus far jumps
 * that force a full regen): after each sync, every window tile still matches
 * single-tile evaluation exactly. */
static void
test_world_slide_chunk_by_chunk_coherent(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    static const int spots[8][2] = { {33, 0}, {65, -31}, {96, 33}, {200, 200},
                                     {-500, -500}, {32, 32}, {-64, 96}, {0, 0} };
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1, sb1);
    for (int s = 0; s < 8; s++) {
        pirr_world_sync(&a, spots[s][0], spots[s][1], (uint64_t)(s + 1));
        assert(rlk_tilemap_get(&a.tm, spots[s][0], spots[s][1]) != NULL);
        for (int i = 0; i < N_TILES; i++) {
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
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    for (uint64_t s = 0; s < 256; s++) {
        pirr_world_t a;
        pirr_world_init(&a, s, t1, v1, sb1);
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
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1, sb1);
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
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP], sb2[PIRR_SUM_CAP], sb3[PIRR_SUM_CAP];
    pirr_world_t a, b, c;
    pirr_world_init(&a, 42, t1, v1, sb1);
    pirr_world_init(&b, 42, t2, v2, sb2);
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
    pirr_world_init(&c, 43, t3, v3, sb3);
    rewind(f);
    assert(pirr_world_load(&c, f) == RLK_E_INVALID);
    assert(c.rw.ndiffs == 0);
    fclose(f);
}

/* Chunk summary: the stored summaries of the loaded window match a
 * brute-force recomputation from single-tile evaluation + macro fields
 * (debug invariant: summary consistent with regenerated content), with the
 * future fields present and zero. */
static void
test_world_summary_matches_recompute(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1, sb1);
    for (int cy = a.win_cy; cy < a.win_cy + PIRR_WINDOW_CY; cy++)
        for (int cx = a.win_cx; cx < a.win_cx + PIRR_WINDOW_CX; cx++) {
            pirr_chunk_summary_t s;
            assert(pirr_world_summary(&a, cx * PIRR_CHUNK, cy * PIRR_CHUNK, &s) == 1);
            /* brute force over the chunk; field slots: alt = 0, hum = 1 */
            pirr_chunk_summary_t b;
            memset(&b, 0, sizeof b);
            b.alt_min = b.hum_min = 1e30f;
            b.alt_max = b.hum_max = -1e30f;
            float asum = 0.0f, hsum = 0.0f;
            for (int dy = 0; dy < PIRR_CHUNK; dy++)
                for (int dx = 0; dx < PIRR_CHUNK; dx++) {
                    const int wx = cx * PIRR_CHUNK + dx, wy = cy * PIRR_CHUNK + dy;
                    rlk_tile_t t;
                    rlk_world_tile(&a.rw, wx, wy, &t);
                    assert(t.type < PIRR_TILE_COUNT);
                    b.tiles[t.type]++;
                    const float al = rlk_world_field(&a.rw, 0, wx, wy) * PIRR_ALT_SCALE_M;
                    const float h = rlk_world_field(&a.rw, 1, wx, wy);
                    if (al < b.alt_min) b.alt_min = al;
                    if (al > b.alt_max) b.alt_max = al;
                    if (h < b.hum_min) b.hum_min = h;
                    if (h > b.hum_max) b.hum_max = h;
                    asum += al;
                    hsum += h;
                }
            b.alt_mean = asum / (float)(PIRR_CHUNK * PIRR_CHUNK);
            b.hum_mean = hsum / (float)(PIRR_CHUNK * PIRR_CHUNK);
            assert(memcmp(s.tiles, b.tiles, sizeof s.tiles) == 0);
            assert(s.alt_min == b.alt_min && s.alt_max == b.alt_max &&
                   s.alt_mean == b.alt_mean);
            assert(s.hum_min == b.hum_min && s.hum_max == b.hum_max &&
                   s.hum_mean == b.hum_mean);
            assert(s.flags == 0 && s.poi == 0);
            int total = 0;
            for (int t = 0; t < PIRR_TILE_COUNT; t++)
                total += s.tiles[t];
            assert(total == PIRR_CHUNK * PIRR_CHUNK);
        }
}

/* A trace (pirr_world_set) updates the stored summary of the affected
 * chunk immediately: counts move, continuous-field stats unchanged. */
static void
test_world_summary_set_updates(void) {
    static rlk_tile_t t1[N_TILES];
    static pirr_tile_vals_t v1[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP];
    pirr_world_t a;
    pirr_world_init(&a, 42, t1, v1, sb1);
    const int mx = a.tm.origin_x + PIRR_WINDOW_W / 2;
    const int my = a.tm.origin_y + PIRR_WINDOW_H / 2;

    pirr_chunk_summary_t before;
    assert(pirr_world_summary(&a, mx, my, &before) == 1);
    rlk_tile_t orig = *pirr_world_tile(&a, mx, my);
    rlk_tile_t m = orig;
    m.type = (uint8_t)((orig.type + 1) % PIRR_TILE_COUNT);
    assert(pirr_world_set(&a, mx, my, m) == RLK_OK);

    pirr_chunk_summary_t after;
    assert(pirr_world_summary(&a, mx, my, &after) == 1);
    assert(after.tiles[orig.type] == before.tiles[orig.type] - 1);
    assert(after.tiles[m.type] == before.tiles[m.type] + 1);
    /* diffs never touch the continuous fields */
    assert(after.alt_min == before.alt_min && after.alt_max == before.alt_max &&
           after.alt_mean == before.alt_mean);
    assert(after.hum_min == before.hum_min && after.hum_max == before.hum_max &&
           after.hum_mean == before.hum_mean);
    assert(after.last_visit == before.last_visit);
}

/* Visit timestamps + save/load: sync stamps last_visit on the visited
 * chunk; after save + load into a fresh same-seed world the record is
 * identical (including last_visit, which the post-load regen does not
 * clobber); an on-demand summary of a never-loaded chunk matches the
 * stored one bit for bit once the window moves there. */
static void
test_world_summary_visit_save_load(void) {
    static rlk_tile_t t1[N_TILES], t2[N_TILES];
    static pirr_tile_vals_t v1[N_TILES], v2[N_TILES];
    static pirr_chunk_rec_t sb1[PIRR_SUM_CAP], sb2[PIRR_SUM_CAP];
    pirr_world_t a, b;
    pirr_world_init(&a, 42, t1, v1, sb1);

    /* on-demand (chunk never loaded): returns 0, not stored */
    pirr_chunk_summary_t od;
    assert(pirr_world_summary(&a, 5000, 5000, &od) == 0);
    assert(od.last_visit == 0);

    pirr_world_sync(&a, 5000, 5000, 7);
    pirr_chunk_summary_t before;
    assert(pirr_world_summary(&a, 5000, 5000, &before) == 1);
    assert(before.last_visit == 7);
    /* stored == on-demand, bit for bit except the visit stamp */
    assert(memcmp(od.tiles, before.tiles, sizeof od.tiles) == 0);
    assert(od.alt_min == before.alt_min && od.alt_max == before.alt_max &&
           od.alt_mean == before.alt_mean);
    assert(od.hum_min == before.hum_min && od.hum_max == before.hum_max &&
           od.hum_mean == before.hum_mean);

    FILE *f = tmpfile();
    assert(f);
    assert(pirr_world_save(&a, f) == RLK_OK);

    pirr_world_init(&b, 42, t2, v2, sb2);
    rewind(f);
    assert(pirr_world_load(&b, f) == RLK_OK);
    pirr_chunk_summary_t after;
    assert(pirr_world_summary(&b, 5000, 5000, &after) == 1);
    assert(after.last_visit == before.last_visit);
    assert(memcmp(after.tiles, before.tiles, sizeof after.tiles) == 0);
    assert(after.alt_min == before.alt_min && after.alt_max == before.alt_max &&
           after.alt_mean == before.alt_mean);
    assert(after.hum_min == before.hum_min && after.hum_max == before.hum_max &&
           after.hum_mean == before.hum_mean);

    /* window chunks of the reloaded world are stored and complete */
    for (int cy = b.win_cy; cy < b.win_cy + PIRR_WINDOW_CY; cy++)
        for (int cx = b.win_cx; cx < b.win_cx + PIRR_WINDOW_CX; cx++) {
            pirr_chunk_summary_t s;
            assert(pirr_world_summary(&b, cx * PIRR_CHUNK, cy * PIRR_CHUNK, &s) == 1);
            int total = 0;
            for (int t = 0; t < PIRR_TILE_COUNT; t++)
                total += s.tiles[t];
            assert(total == PIRR_CHUNK * PIRR_CHUNK);
        }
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
    test_world_slide_chunk_by_chunk_coherent();
    test_world_spawn_plausible();
    test_world_set_applies_everywhere();
    test_world_save_load_roundtrip();
    test_world_summary_matches_recompute();
    test_world_summary_set_updates();
    test_world_summary_visit_save_load();
    return 0;
}
