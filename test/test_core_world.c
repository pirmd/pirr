#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "pirr.h"

#define N_TILES (PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES)

/* World ready to read: init + window loaded at the origin. */
static void
init_world(pirr_world_t *w, uint64_t seed, pirr_world_buffers_t *buf) {
    pirr_world_init(w, seed, buf);
    pirr_world_sync(w, 0, 0, 0);
}

/* Same seed -> identical window tiles and identical continuous values. */
static void
test_world_same_seed_identical(void) {
    static pirr_world_buffers_t b1, b2;
    pirr_world_t a, b;
    init_world(&a, 42, &b1);
    init_world(&b, 42, &b2);
    assert(memcmp(b1.tile, b2.tile, sizeof(b1.tile)) == 0);
    assert(memcmp(b1.vals, b2.vals, sizeof(b1.vals)) == 0);
}

/* Different seed -> different world. */
static void
test_world_different_seed_different(void) {
    static pirr_world_buffers_t b1, b3;
    pirr_world_t a, c;
    init_world(&a, 42, &b1);
    init_world(&c, 43, &b3);
    assert(memcmp(b1.tile, b3.tile, sizeof(b1.tile)) != 0);
}

/* Purity: tile values are a pure function of (seed, wx, wy) -- generating
 * another seed in between must not perturb a re-init of the first. */
static void
test_world_reinit_same_seed_reproduces(void) {
    static pirr_world_buffers_t b1, b3, b4;
    pirr_world_t a, c, d;
    init_world(&a, 42, &b1);
    init_world(&c, 43, &b3);
    init_world(&d, 42, &b4);
    assert(memcmp(b1.tile, b4.tile, sizeof(b1.tile)) == 0);
    assert(memcmp(b1.vals, b4.vals, sizeof(b1.vals)) == 0);
}

/* Tile types in range; continuous values in their documented ranges. */
static void
test_world_types_and_value_ranges(void) {
    static pirr_world_buffers_t b1;
    pirr_world_t a;
    init_world(&a, 42, &b1);
    for (int i = 0; i < N_TILES; i++) {
        assert(b1.tile[i].kind < PIRR_TILE_COUNT);
        assert(b1.vals[i].altitude >= 0.0f && b1.vals[i].altitude <= PIRR_ALT_SCALE_M);
        assert(b1.vals[i].humidity >= 0.0f && b1.vals[i].humidity <= 1.0f);
        assert(b1.vals[i].temperature > -60.0f && b1.vals[i].temperature < 60.0f);
        assert(b1.vals[i].fertility >= 0.0f && b1.vals[i].fertility <= 1.0f);
        assert(b1.vals[i].cover >= 0.0f && b1.vals[i].cover <= 1.0f);
    }
}

/* Non-degenerate: values actually vary across the window. */
static void
test_world_values_vary(void) {
    static pirr_world_buffers_t b1;
    pirr_world_t a;
    init_world(&a, 42, &b1);
    int varies = 0;
    for (int i = 1; i < N_TILES; i++) {
        if (b1.vals[i].altitude != b1.vals[0].altitude || b1.vals[i].humidity != b1.vals[0].humidity) {
            varies = 1;
            break;
        }
    }
    assert(varies);
}

/* Accessor bounds: NULL outside the loaded window, exact pointer inside. */
static void
test_world_accessor_bounds(void) {
    static pirr_world_buffers_t b1;
    pirr_world_t a;
    init_world(&a, 42, &b1);
    const int ox = a.tm.origin_x, oy = a.tm.origin_y;
    assert(pirr_world_vals(&a, ox - 1, oy) == NULL);
    assert(pirr_world_vals(&a, ox, oy - 1) == NULL);
    assert(pirr_world_vals(&a, ox + PIRR_WINDOW_NTILES, oy) == NULL);
    assert(pirr_world_vals(&a, ox, oy) == &b1.vals[0]);
    assert(pirr_world_vals(&a, ox + PIRR_WINDOW_NTILES - 1,
                           oy + PIRR_WINDOW_NTILES - 1) ==
           &b1.vals[N_TILES - 1]);
    assert(pirr_world_tile(&a, ox - 1, oy) == NULL);
    assert(pirr_world_tile(&a, ox, oy + PIRR_WINDOW_NTILES) == NULL);
    assert(pirr_world_tile(&a, ox, oy) == &b1.tile[0]);
    assert(pirr_world_tile(&a, ox + PIRR_WINDOW_NTILES - 1,
                           oy + PIRR_WINDOW_NTILES - 1) ==
           &b1.tile[N_TILES - 1]);
}

/* Seam coherence: every loaded window tile is exactly the single-tile
 * evaluation of the chunked world -- no artefact at chunk or window
 * borders. Also, the macro layer (field slot 0 = altitude) agrees with the
 * fine vals. */
static void
test_world_window_matches_single_tile_eval(void) {
    static pirr_world_buffers_t b1;
    pirr_world_t a;
    init_world(&a, 42, &b1);
    for (int ly = 0; ly < PIRR_WINDOW_NTILES; ly++)
        for (int lx = 0; lx < PIRR_WINDOW_NTILES; lx++) {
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
    static pirr_world_buffers_t b1;
    static const int spots[4][2] = { {1000, 1000}, {-5000, 777}, {32, -32}, {-97, 65} };
    pirr_world_t a;
    init_world(&a, 42, &b1);
    for (int s = 0; s < 4; s++) {
        pirr_world_sync(&a, spots[s][0], spots[s][1], (uint64_t)(s + 1));
        assert(rlk_tilemap_get(&a.tm, spots[s][0], spots[s][1]) != NULL);
        for (int i = 0; i < N_TILES; i += 97) {   /* sparse spot check */
            const int wx = a.tm.origin_x + i % PIRR_WINDOW_NTILES;
            const int wy = a.tm.origin_y + i / PIRR_WINDOW_NTILES;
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
    static pirr_world_buffers_t b1;
    static const int spots[8][2] = { {33, 0}, {65, -31}, {96, 33}, {200, 200},
                                     {-500, -500}, {32, 32}, {-64, 96}, {0, 0} };
    pirr_world_t a;
    init_world(&a, 42, &b1);
    for (int s = 0; s < 8; s++) {
        pirr_world_sync(&a, spots[s][0], spots[s][1], (uint64_t)(s + 1));
        assert(rlk_tilemap_get(&a.tm, spots[s][0], spots[s][1]) != NULL);
        for (int i = 0; i < N_TILES; i++) {
            const int wx = a.tm.origin_x + i % PIRR_WINDOW_NTILES;
            const int wy = a.tm.origin_y + i / PIRR_WINDOW_NTILES;
            rlk_tile_t single;
            rlk_world_tile(&a.rw, wx, wy, &single);
            assert(memcmp(&a.tm.tiles[i], &single, sizeof(single)) == 0);
        }
    }
}

/* Spawn over many seeds: found, on enterable land, with water nearby. */
static void
test_world_spawn_plausible(void) {
    static pirr_world_buffers_t b1;
    for (uint64_t s = 0; s < 256; s++) {
        pirr_world_t a;
        init_world(&a, s, &b1);
        int sx, sy;
        assert(pirr_world_spawn(&a, &sx, &sy) == 1);
        rlk_tile_t t;
        rlk_world_tile(&a.rw, sx, sy, &t);
        assert(pirr_tile_enterable(t.kind));
        int water_near = 0;
        for (int dy = -4; dy <= 4 && !water_near; dy++)
            for (int dx = -4; dx <= 4; dx++) {
                rlk_tile_t nt;
                rlk_world_tile(&a.rw, sx + dx, sy + dy, &nt);
                if (nt.kind == PIRR_TILE_WATER) {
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
    static pirr_world_buffers_t b1;
    pirr_world_t a;
    init_world(&a, 42, &b1);
    const int mx = a.tm.origin_x + PIRR_WINDOW_NTILES / 2;
    const int my = a.tm.origin_y + PIRR_WINDOW_NTILES / 2;

    rlk_tile_t orig = *pirr_world_tile(&a, mx, my);
    rlk_tile_t m1 = orig;
    m1.kind = (uint8_t)((orig.kind + 1) % PIRR_TILE_COUNT);
    rlk_tile_t m2 = orig;
    m2.kind = (uint8_t)((orig.kind + 2) % PIRR_TILE_COUNT);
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
    static pirr_world_buffers_t b1, b2, b3;
    pirr_world_t a, b, c;
    init_world(&a, 42, &b1);
    init_world(&b, 42, &b2);
    const int mx = a.tm.origin_x + PIRR_WINDOW_NTILES / 2;
    const int my = a.tm.origin_y + PIRR_WINDOW_NTILES / 2;

    rlk_tile_t orig = *pirr_world_tile(&a, mx, my);
    rlk_tile_t marker = orig;
    marker.kind = (uint8_t)((orig.kind + 1) % PIRR_TILE_COUNT);
    assert(pirr_world_set(&a, mx, my, marker) == RLK_OK);

    FILE *f = tmpfile();
    assert(f);
    assert(pirr_world_save(&a, f) == RLK_OK);

    /* the file starts with the rlk section, little-endian: magic, version 2 */
    rewind(f);
    uint8_t hdr[8];
    const size_t got = fread(hdr, 1, sizeof hdr, f);
    assert(got == sizeof hdr);
    assert(hdr[0] == 0x57 && hdr[1] == 0x4B && hdr[2] == 0x4C && hdr[3] == 0x52);
    assert(hdr[4] == 2 && hdr[5] == 0 && hdr[6] == 0 && hdr[7] == 0);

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
    assert(memcmp(b1.tile, b2.tile, sizeof(b1.tile)) == 0);
    assert(memcmp(b1.vals, b2.vals, sizeof(b1.vals)) == 0);

    /* A save from another seed is rejected, the diff list stays empty. */
    init_world(&c, 43, &b3);
    rewind(f);
    assert(pirr_world_load(&c, f) == RLK_E_INVALID);
    assert(c.rw.ndiffs == 0);
    fclose(f);
}

/* Corrupted save: a diff with an out-of-range tile kind or an undefined
 * flag bit is rejected before any regen (no out-of-bounds table access),
 * and the failed load leaves the diff list empty. */
static void
test_world_load_rejects_bad_diff(void) {
    static pirr_world_buffers_t b1, b2;
    pirr_world_t a, b;
    init_world(&a, 42, &b1);
    init_world(&b, 42, &b2);
    const int mx = a.tm.origin_x + PIRR_WINDOW_NTILES / 2;
    const int my = a.tm.origin_y + PIRR_WINDOW_NTILES / 2;

    rlk_tile_t marker = *pirr_world_tile(&a, mx, my);
    marker.flags |= PIRR_TILE_FLAG_MARKED;
    assert(pirr_world_set(&a, mx, my, marker) == RLK_OK);
    assert(a.rw.ndiffs == 1);

    FILE *f = tmpfile();
    assert(f);
    assert(pirr_world_save(&a, f) == RLK_OK);

    /* rlk section layout, little-endian: 24-byte header, then one 13-byte
     * record per diff: wx, wy, kind, flags, biome, variant, depth. */
    const long type_off = 24 + 8;
    const long flags_off = 24 + 9;

    rewind(f);
    assert(fseek(f, type_off, SEEK_SET) == 0);
    assert(fputc(0xFF, f) != EOF);            /* kind out of range */
    rewind(f);
    assert(pirr_world_load(&b, f) == RLK_E_INVALID);
    assert(b.rw.ndiffs == 0);

    rewind(f);
    assert(fseek(f, type_off, SEEK_SET) == 0);
    assert(fputc(marker.kind, f) != EOF);     /* restore a valid kind */
    assert(fseek(f, flags_off, SEEK_SET) == 0);
    assert(fputc(0x80, f) != EOF);            /* undefined flag bit */
    rewind(f);
    assert(pirr_world_load(&b, f) == RLK_E_INVALID);
    assert(b.rw.ndiffs == 0);

    /* same file with both bytes valid again: loads fine */
    rewind(f);
    assert(fseek(f, flags_off, SEEK_SET) == 0);
    assert(fputc(marker.flags, f) != EOF);
    rewind(f);
    assert(pirr_world_load(&b, f) == RLK_OK);
    assert(b.rw.ndiffs == 1);
    assert(memcmp(pirr_world_tile(&b, mx, my), &marker, sizeof(marker)) == 0);
    fclose(f);
}

/* Chunk summary: the stored summaries of the loaded window match a
 * brute-force recomputation from single-tile evaluation + macro fields
 * (debug invariant: summary consistent with regenerated content), with the
 * future fields present and zero. */
static void
test_world_summary_matches_recompute(void) {
    static pirr_world_buffers_t b1;
    pirr_world_t a;
    init_world(&a, 42, &b1);
    for (int cy = a.win_cy; cy < a.win_cy + PIRR_WINDOW_NCHUNKS; cy++)
        for (int cx = a.win_cx; cx < a.win_cx + PIRR_WINDOW_NCHUNKS; cx++) {
            pirr_chunk_summary_t s;
            assert(pirr_world_summary(&a, cx * PIRR_CHUNK_SIZE,
                                      cy * PIRR_CHUNK_SIZE, &s) == 1);
            /* brute force over the chunk; field slots: alt = 0, hum = 1 */
            pirr_chunk_summary_t b;
            memset(&b, 0, sizeof b);
            b.altitude_min = b.humidity_min = 1e30f;
            b.altitude_max = b.humidity_max = -1e30f;
            float asum = 0.0f, hsum = 0.0f;
            for (int dy = 0; dy < PIRR_CHUNK_SIZE; dy++)
                for (int dx = 0; dx < PIRR_CHUNK_SIZE; dx++) {
                    const int wx = cx * PIRR_CHUNK_SIZE + dx;
                    const int wy = cy * PIRR_CHUNK_SIZE + dy;
                    rlk_tile_t t;
                    rlk_world_tile(&a.rw, wx, wy, &t);
                    assert(t.kind < PIRR_TILE_COUNT);
                    b.tile_counts[t.kind]++;
                    const float al = rlk_world_field(&a.rw, 0, wx, wy) * PIRR_ALT_SCALE_M;
                    const float h = rlk_world_field(&a.rw, 1, wx, wy);
                    if (al < b.altitude_min) b.altitude_min = al;
                    if (al > b.altitude_max) b.altitude_max = al;
                    if (h < b.humidity_min) b.humidity_min = h;
                    if (h > b.humidity_max) b.humidity_max = h;
                    asum += al;
                    hsum += h;
                }
            b.altitude_mean = asum / (float)(PIRR_CHUNK_SIZE * PIRR_CHUNK_SIZE);
            b.humidity_mean = hsum / (float)(PIRR_CHUNK_SIZE * PIRR_CHUNK_SIZE);
            assert(memcmp(s.tile_counts, b.tile_counts,
                          sizeof s.tile_counts) == 0);
            assert(s.altitude_min == b.altitude_min
                   && s.altitude_max == b.altitude_max
                   && s.altitude_mean == b.altitude_mean);
            assert(s.humidity_min == b.humidity_min
                   && s.humidity_max == b.humidity_max
                   && s.humidity_mean == b.humidity_mean);
            int total = 0;
            for (int t = 0; t < PIRR_TILE_COUNT; t++)
                total += s.tile_counts[t];
            assert(total == PIRR_CHUNK_SIZE * PIRR_CHUNK_SIZE);
        }
}

/* A trace (pirr_world_set) updates the stored summary of the affected
 * chunk immediately: counts move, continuous-field stats unchanged. */
static void
test_world_summary_set_updates(void) {
    static pirr_world_buffers_t b1;
    pirr_world_t a;
    init_world(&a, 42, &b1);
    const int mx = a.tm.origin_x + PIRR_WINDOW_NTILES / 2;
    const int my = a.tm.origin_y + PIRR_WINDOW_NTILES / 2;

    pirr_chunk_summary_t before;
    assert(pirr_world_summary(&a, mx, my, &before) == 1);
    const uint64_t lv = pirr_world_last_visit(&a, mx, my);
    rlk_tile_t orig = *pirr_world_tile(&a, mx, my);
    rlk_tile_t m = orig;
    m.kind = (uint8_t)((orig.kind + 1) % PIRR_TILE_COUNT);
    assert(pirr_world_set(&a, mx, my, m) == RLK_OK);

    pirr_chunk_summary_t after;
    assert(pirr_world_summary(&a, mx, my, &after) == 1);
    assert(after.tile_counts[orig.kind] == before.tile_counts[orig.kind] - 1);
    assert(after.tile_counts[m.kind] == before.tile_counts[m.kind] + 1);
    /* diffs never touch the continuous fields */
    assert(after.altitude_min == before.altitude_min
           && after.altitude_max == before.altitude_max
           && after.altitude_mean == before.altitude_mean);
    assert(after.humidity_min == before.humidity_min
           && after.humidity_max == before.humidity_max
           && after.humidity_mean == before.humidity_mean);
    assert(pirr_world_last_visit(&a, mx, my) == lv);
}

/* Visit timestamps + save/load: sync stamps last_visit on the visited
 * chunk; after save + load into a fresh same-seed world the record is
 * identical (including last_visit, which the post-load regen does not
 * clobber); an on-demand summary of a never-loaded chunk matches the
 * stored one bit for bit once the window moves there. */
static void
test_world_summary_visit_save_load(void) {
    static pirr_world_buffers_t b1, b2;
    pirr_world_t a, b;
    init_world(&a, 42, &b1);

    /* on-demand (chunk never loaded): returns 0, not stored, clock 0 */
    pirr_chunk_summary_t od;
    assert(pirr_world_summary(&a, 5000, 5000, &od) == 0);
    assert(pirr_world_last_visit(&a, 5000, 5000) == 0);

    pirr_world_sync(&a, 5000, 5000, 7);
    pirr_chunk_summary_t before;
    assert(pirr_world_summary(&a, 5000, 5000, &before) == 1);
    assert(pirr_world_last_visit(&a, 5000, 5000) == 7);
    /* stored == on-demand, bit for bit except the visit stamp */
    assert(memcmp(od.tile_counts, before.tile_counts,
                  sizeof od.tile_counts) == 0);
    assert(od.altitude_min == before.altitude_min
           && od.altitude_max == before.altitude_max
           && od.altitude_mean == before.altitude_mean);
    assert(od.humidity_min == before.humidity_min
           && od.humidity_max == before.humidity_max
           && od.humidity_mean == before.humidity_mean);

    FILE *f = tmpfile();
    assert(f);
    assert(pirr_world_save(&a, f) == RLK_OK);

    init_world(&b, 42, &b2);
    rewind(f);
    assert(pirr_world_load(&b, f) == RLK_OK);
    pirr_chunk_summary_t after;
    assert(pirr_world_summary(&b, 5000, 5000, &after) == 1);
    assert(pirr_world_last_visit(&b, 5000, 5000) ==
           pirr_world_last_visit(&a, 5000, 5000));
    assert(memcmp(after.tile_counts, before.tile_counts,
                  sizeof after.tile_counts) == 0);
    assert(after.altitude_min == before.altitude_min
           && after.altitude_max == before.altitude_max
           && after.altitude_mean == before.altitude_mean);
    assert(after.humidity_min == before.humidity_min
           && after.humidity_max == before.humidity_max
           && after.humidity_mean == before.humidity_mean);

    /* window chunks of the reloaded world are stored and complete */
    for (int cy = b.win_cy; cy < b.win_cy + PIRR_WINDOW_NCHUNKS; cy++)
        for (int cx = b.win_cx; cx < b.win_cx + PIRR_WINDOW_NCHUNKS; cx++) {
            pirr_chunk_summary_t s;
            assert(pirr_world_summary(&b, cx * PIRR_CHUNK_SIZE,
                                      cy * PIRR_CHUNK_SIZE, &s) == 1);
            int total = 0;
            for (int t = 0; t < PIRR_TILE_COUNT; t++)
                total += s.tile_counts[t];
            assert(total == PIRR_CHUNK_SIZE * PIRR_CHUNK_SIZE);
        }
    fclose(f);
}

/* tile_anywhere / alt_anywhere outside the window: evaluated on the
 * spot (pure worldgen + diffs), identical to the window tile once
 * the window slides onto it; inside, alt_anywhere equals the vals
 * altitude. */
static void
test_world_tile_anywhere_outside_window(void) {
    static pirr_world_buffers_t b1;
    pirr_world_t a;
    init_world(&a, 42, &b1);

    const int wx = a.tm.origin_x - 50, wy = a.tm.origin_y - 37;
    assert(!pirr_world_tile(&a, wx, wy));
    const rlk_tile_t any = pirr_world_tile_anywhere(&a, wx, wy);
    assert(fabsf(pirr_world_alt_anywhere(&a, wx, wy)
                 - rlk_world_field(&a.rw, 0, wx, wy) * PIRR_ALT_SCALE_M) < 1e-3f);

    /* a diff on that far tile is applied by tile_anywhere as well */
    rlk_tile_t marked = any;
    marked.flags |= PIRR_TILE_FLAG_MARKED;
    assert(pirr_world_set(&a, wx, wy, marked) == RLK_OK);
    assert(pirr_world_tile_anywhere(&a, wx, wy).flags & PIRR_TILE_FLAG_MARKED);

    /* slide the window onto the tile: identical tile and altitude */
    pirr_world_sync(&a, wx, wy, 0);
    const rlk_tile_t *t = pirr_world_tile(&a, wx, wy);
    assert(t && memcmp(t, &marked, sizeof(marked)) == 0);
    const pirr_tile_vals_t *v = pirr_world_vals(&a, wx, wy);
    assert(v && fabsf(pirr_world_alt_anywhere(&a, wx, wy)
                      - v->altitude) < 1e-6f);
}

/* Display names: exact per kind, "unknown" outside the enum. */
static void
test_tile_kind_name(void) {
    assert(strcmp(pirr_tile_kind_name(PIRR_TILE_WATER), "water") == 0);
    assert(strcmp(pirr_tile_kind_name(PIRR_TILE_SAND), "sand") == 0);
    assert(strcmp(pirr_tile_kind_name(PIRR_TILE_GRASS), "grass") == 0);
    assert(strcmp(pirr_tile_kind_name(PIRR_TILE_FOREST), "forest") == 0);
    assert(strcmp(pirr_tile_kind_name(PIRR_TILE_ROCK), "rock") == 0);
    assert(strcmp(pirr_tile_kind_name(PIRR_TILE_COUNT), "unknown") == 0);
    assert(strcmp(pirr_tile_kind_name((pirr_tile_kind_t)255),
                  "unknown") == 0);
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
    test_world_load_rejects_bad_diff();
    test_world_summary_matches_recompute();
    test_world_summary_set_updates();
    test_world_summary_visit_save_load();
    test_world_tile_anywhere_outside_window();
    test_tile_kind_name();
    return 0;
}
