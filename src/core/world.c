#include <assert.h>
#include <float.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#include "rlk.h"
#include "world.h"

/* Noise fields sampled by the generator: indexes into rlk_wg_t.fields
 * and rlk_wg_ctx_t.field. */
enum { F_ALT, F_HUM, F_TMP, F_COUNT };

/* Tile flags a save may hold; load rejects any other bit. */
#define PIRR_TILE_FLAG_DEFINED (PIRR_TILE_FLAG_MARKED | \
                                PIRR_TILE_FLAG_HARVESTED)

#define SPAWN_SCAN_HALF    128   /* spawn scan rect half-size, tiles */
#define SPAWN_WATER_RADIUS 4     /* water within this Chebyshev radius */
#define SPAWN_MAX_SLOPE    0.03f /* max |alt delta| to a cardinal neighbour */

/* Zone writer: fills the rlk tile (kind = zone index, see world.h) and the
 * continuous vals in the same pass. Tiles probed outside the fill
 * rect (single-tile evaluation, spawn scan) only get the rlk tile. */
static void
write_tile(const rlk_wg_ctx_t *ctx, const void *data, rlk_tile_t *out) {
    const pirr_vals_target_t *d = data;
    const float alt = ctx->field[F_ALT];
    const float hum = ctx->field[F_HUM];
    const float tmpn = ctx->field[F_TMP];

    if (rlk_rect_contains(&d->area, ctx->wx, ctx->wy)) {
        const int lx = ctx->wx - d->area.x, ly = ctx->wy - d->area.y;
        pirr_tile_vals_t *v =
            &d->vals[(size_t)ly * (size_t)d->area.w + (size_t)lx];
        v->altitude    = alt * PIRR_ALT_SCALE_M;                     /* m */
        v->humidity    = hum;
        /* Latitude from absolute world Y: values stay a pure function of
         * (seed, wx, wy), independent of any window or chunk size. */
        v->temperature = 18.0f - 22.0f * ((float)ctx->wy / 512.0f)
                       + (tmpn - 0.5f) * 4.0f;            /* deg C */
        /* Sampled FBM fields are in [0,1) by construction (rlk/wg.h
         * field-range contract), and hum*(1-0.5*alt) stays in [0,1) too:
         * no clamp needed. */
        v->fertility   = hum * (1.0f - 0.5f * alt);
        v->cover       = hum;
    }

    out->kind    = ctx->zone;   /* zone order == pirr_tile_kind_t */
    out->variant = (uint8_t)(rlk_wg_rand(ctx->wg, ctx->wx, ctx->wy, 99) * 3.0f);
}

/* Summary of chunk (cx, cy) into *out. In-window chunks are read from
 * the window buffers (post-diff) in the same row-major order as a pure
 * tile-by-tile evaluation, so both paths agree bit for bit. */
static void
compute_chunk_summary(const pirr_world_t *w, int cx, int cy,
                      pirr_chunk_summary_t *out) {
    const int ox = cx * PIRR_CHUNK_SIZE, oy = cy * PIRR_CHUNK_SIZE;
    const int in_win =
        cx >= w->win_cx && cx < w->win_cx + PIRR_WINDOW_NCHUNKS &&
        cy >= w->win_cy && cy < w->win_cy + PIRR_WINDOW_NCHUNKS;
    pirr_chunk_summary_t s;
    memset(&s, 0, sizeof s);
    s.altitude_min = s.humidity_min = FLT_MAX;
    s.altitude_max = s.humidity_max = -FLT_MAX;
    float alt_sum = 0.0f, hum_sum = 0.0f;
    for (int dy = 0; dy < PIRR_CHUNK_SIZE; dy++)
        for (int dx = 0; dx < PIRR_CHUNK_SIZE; dx++) {
            const int wx = ox + dx, wy = oy + dy;
            int kind;
            float a, h;
            if (in_win) {
                const int i = rlk_tilemap_index(&w->tm, wx, wy);
                assert(i >= 0);
                kind = w->tm.tiles[i].kind;
                a = w->vals[i].altitude;
                h = w->vals[i].humidity;
            } else {
                rlk_tile_t t;
                rlk_world_tile(&w->rw, wx, wy, &t);
                kind = t.kind;
                a = rlk_world_field(&w->rw, F_ALT, wx, wy) * PIRR_ALT_SCALE_M;
                h = rlk_world_field(&w->rw, F_HUM, wx, wy);
            }
            assert(kind < PIRR_TILE_COUNT);
            s.tile_counts[kind]++;
            if (a < s.altitude_min) s.altitude_min = a;
            if (a > s.altitude_max) s.altitude_max = a;
            if (h < s.humidity_min) s.humidity_min = h;
            if (h > s.humidity_max) s.humidity_max = h;
            alt_sum += a;
            hum_sum += h;
        }
    s.altitude_mean = alt_sum / (float)(PIRR_CHUNK_SIZE * PIRR_CHUNK_SIZE);
    s.humidity_mean = hum_sum / (float)(PIRR_CHUNK_SIZE * PIRR_CHUNK_SIZE);
    *out = s;
}

void
pirr_world_init(pirr_world_t *w, uint64_t seed, pirr_world_buffers_t *buf) {
    assert(w && buf);

    *w = (pirr_world_t){0};
    w->seed = seed;
    w->vals = buf->vals;
    rlk_world_chunks_init(&w->chunks, seed, PIRR_SUM_CAP,
                          (int)sizeof(pirr_chunk_summary_t), buf->sum.b);

    rlk_wg_t *wg = &w->rw.wg;
    wg->seed = seed;
    wg->nsampled = F_COUNT;
    wg->fields[F_ALT] = (rlk_wg_field_t){ .kind = RLK_WG_FBM, .salt = 11,
                                          .octaves = 4, .freq = 0.08f,
                                          .gain = 0.5f };
    wg->fields[F_HUM] = (rlk_wg_field_t){ .kind = RLK_WG_FBM, .salt = 23,
                                          .octaves = 4, .freq = 0.11f,
                                          .gain = 0.5f };
    wg->fields[F_TMP] = (rlk_wg_field_t){ .kind = RLK_WG_FBM, .salt = 37,
                                          .octaves = 2, .freq = 0.25f,
                                          .gain = 0.5f };

    wg->naxes = 2;
    wg->axes[0] = (rlk_wg_axis_t){ .slot = F_ALT, .jitter_slot = RLK_WG_NONE,
                                  .jitter_amp = 0.0f };
    wg->axes[1] = (rlk_wg_axis_t){ .slot = F_HUM, .jitter_slot = F_TMP,
                                  .jitter_amp = 0.03f };

    /* Zones in pirr_tile_kind_t order; classification picks the largest
     * margin, so overlapping boxes are fine. */
    wg->nzones = PIRR_TILE_COUNT;
    for (int i = 0; i < PIRR_TILE_COUNT; i++) {
        rlk_wg_zone_t *z = &wg->zones[i];
        z->write = write_tile;
        z->data  = &w->vals_target;
        for (int a = 0; a < RLK_WG_MAX_AXES; a++) {
            z->lo[a] = -RLK_WG_AXIS_UNBOUNDED;
            z->hi[a] =  RLK_WG_AXIS_UNBOUNDED;
        }
    }
    wg->zones[PIRR_TILE_WATER].hi[0]  = PIRR_SEA_LEVEL;
    wg->zones[PIRR_TILE_SAND].lo[0]   = PIRR_SEA_LEVEL;
    wg->zones[PIRR_TILE_SAND].hi[0]   = PIRR_BEACH_LEVEL;
    wg->zones[PIRR_TILE_GRASS].lo[0]  = PIRR_BEACH_LEVEL;
    wg->zones[PIRR_TILE_GRASS].hi[0]  = PIRR_ROCK_LEVEL;
    wg->zones[PIRR_TILE_GRASS].hi[1]  = PIRR_FOREST_HUM;
    wg->zones[PIRR_TILE_FOREST].lo[0] = PIRR_BEACH_LEVEL;
    wg->zones[PIRR_TILE_FOREST].hi[0] = PIRR_ROCK_LEVEL;
    wg->zones[PIRR_TILE_FOREST].lo[1] = PIRR_FOREST_HUM;
    wg->zones[PIRR_TILE_ROCK].lo[0]   = PIRR_ROCK_LEVEL;

    wg->inside_scale = 0.05f;
    wg->border_width = 0.05f;

    w->rw.chunk_size = PIRR_CHUNK_SIZE;
    w->rw.diffs = w->diff_buf;
    w->rw.diff_cap = PIRR_DIFF_CAP;

    /* Lattice-noise memoization for field sampling: bit-identical output,
     * faster chunk fills. rlk_world_init -> rlk_wg_init propagates it to
     * the per-field noise generators, so set wg->cache first. */
    rlk_noise_cache_init(&w->noise_cache, PIRR_NOISE_CACHE_CAP,
                         buf->noise_slots);
    wg->cache = &w->noise_cache;

    rlk_world_init(&w->rw);

    rlk_tilemap_init(&w->tm, PIRR_WINDOW_NTILES, PIRR_WINDOW_NTILES, buf->tile,
                     (size_t)PIRR_WINDOW_NTILES * PIRR_WINDOW_NTILES
                     * sizeof(rlk_tile_t));
    /* All-zero win_*: nothing loaded yet, the first pirr_world_sync
     * fills the window. */
}

/* Shared end of both regen paths: re-apply the diffs, then summarize the
 * window chunks with no record yet, reading the fresh window buffers
 * (bit-identical to pure evaluation). Existing records are kept;
 * pirr_world_set refreshes them on every diff. */
static void
regen_window_finish(pirr_world_t *w) {
    for (int i = 0; i < w->rw.ndiffs; i++) {
        const rlk_world_diff_t *d = &w->rw.diffs[i];
        rlk_tilemap_set(&w->tm, d->wx, d->wy, d->tile);
    }
    for (int cy = w->win_cy; cy < w->win_cy + PIRR_WINDOW_NCHUNKS; cy++)
        for (int cx = w->win_cx; cx < w->win_cx + PIRR_WINDOW_NCHUNKS; cx++) {
            if (rlk_world_chunk_find(&w->chunks, cx, cy, NULL))
                continue;
            pirr_chunk_summary_t *s =
                rlk_world_chunk_upsert(&w->chunks, cx, cy);
            if (!s)
                continue;   /* table full: computed on demand instead */
            compute_chunk_summary(w, cx, cy, s);
        }
}

/* Full (re)generation of the loaded window at the current win_cx/win_cy. */
static void
regen_window_full(pirr_world_t *w) {
    const int W = PIRR_WINDOW_NTILES;
    const int ox = w->win_cx * PIRR_CHUNK_SIZE;
    const int oy = w->win_cy * PIRR_CHUNK_SIZE;
    w->tm.origin_x = ox;
    w->tm.origin_y = oy;
    w->vals_target = (pirr_vals_target_t){ .vals = w->vals,
                                           .area = { ox, oy, W, W } };
    rlk_wg_fill(&w->rw.wg, &w->tm);
    regen_window_finish(w);
}

/* Fill one entering band through the scratch buffers, then copy it into the
 * window with a stride. vertical: a CHUNK-wide column at x = ox + at;
 * otherwise a CHUNK-high row at y = oy + at. A diagonal slide fills the
 * corner twice; both fills compute the same pure function, so the result
 * is identical. */
static void
fill_band(pirr_world_t *w, int vertical, int at, int ox, int oy,
          rlk_tile_t *band_t, pirr_tile_vals_t *band_v) {
    const int W = PIRR_WINDOW_NTILES, H = PIRR_WINDOW_NTILES;
    const int bw = vertical ? PIRR_CHUNK_SIZE : W;  /* band width, tiles */
    const int bh = vertical ? H : PIRR_CHUNK_SIZE;  /* band lines */
    const int bx = vertical ? ox + at : ox;
    const int by = vertical ? oy : oy + at;
    rlk_tilemap_t bt = { .w = bw, .h = bh, .origin_x = bx, .origin_y = by,
                         .tiles = band_t };
    w->vals_target = (pirr_vals_target_t){ .vals = band_v,
                                           .area = { bx, by, bw, bh } };
    rlk_wg_fill(&w->rw.wg, &bt);
    for (int i = 0; i < bh; i++) {
        const size_t dst = vertical ? (size_t)(i * W + at)
                                    : (size_t)((at + i) * W);
        memcpy(&w->tm.tiles[dst], &band_t[(size_t)(i * bw)],
               (size_t)bw * sizeof(rlk_tile_t));
        memcpy(&w->vals[dst], &band_v[(size_t)(i * bw)],
               (size_t)bw * sizeof(pirr_tile_vals_t));
    }
}

/* Slide the window by (dx, dy) chunks, |dx|,|dy| <= 1: shift the kept
 * tiles/values in place, then fill only the entering band(s) through a
 * scratch band tilemap. Bit-identical to a full regen: the world is a pure
 * function of (seed, wx, wy) and the diffs are re-applied on regen. */
static void
regen_window_slide(pirr_world_t *w, int dx, int dy) {
    const int ox = w->win_cx * PIRR_CHUNK_SIZE;
    const int oy = w->win_cy * PIRR_CHUNK_SIZE;
    /* buffer shift */
    const int sx = dx * PIRR_CHUNK_SIZE, sy = dy * PIRR_CHUNK_SIZE;
    const int W = PIRR_WINDOW_NTILES, H = PIRR_WINDOW_NTILES;

    /* Kept region in new buffer coords: new(bx,by) = old(bx+sx,by+sy).
     * Row memmove is overlap-safe; y iterates ascending when sy >= 0. */
    const int kx0 = sx > 0 ? 0 : -sx, kx1 = sx > 0 ? W - sx : W;
    const int ky0 = sy > 0 ? 0 : -sy, ky1 = sy > 0 ? H - sy : H;
    for (int by = sy >= 0 ? ky0 : ky1 - 1; sy >= 0 ? by < ky1 : by >= ky0;
         by += sy >= 0 ? 1 : -1) {
        const int old_y = by + sy;
        memmove(&w->tm.tiles[(size_t)(by * W + kx0)],
                &w->tm.tiles[(size_t)(old_y * W + kx0 + sx)],
                (size_t)(kx1 - kx0) * sizeof(rlk_tile_t));
        memmove(&w->vals[(size_t)(by * W + kx0)],
                &w->vals[(size_t)(old_y * W + kx0 + sx)],
                (size_t)(kx1 - kx0) * sizeof(pirr_tile_vals_t));
    }
    w->tm.origin_x = ox;
    w->tm.origin_y = oy;

    /* 32x96 and 96x32 bands have the same entry count, so one scratch
     * buffer pair serves both orientations. */
    rlk_tile_t band_t[PIRR_CHUNK_SIZE * PIRR_WINDOW_NTILES];
    pirr_tile_vals_t band_v[PIRR_CHUNK_SIZE * PIRR_WINDOW_NTILES];
    if (dx != 0)
        fill_band(w, 1, dx > 0 ? W - PIRR_CHUNK_SIZE : 0, ox, oy,
                  band_t, band_v);
    if (dy != 0)
        fill_band(w, 0, dy > 0 ? H - PIRR_CHUNK_SIZE : 0, ox, oy,
                  band_t, band_v);
    w->vals_target = (pirr_vals_target_t){ .vals = w->vals,
                                           .area = { ox, oy, W, H } };
    regen_window_finish(w);
}

/* (Re)generate the loaded window at the current win_cx/win_cy: a slide of at
 * most one chunk per axis reuses the overlapping tiles (partial fill, ~3x
 * less fill work); anything else is a full regen. */
static void
regen_window(pirr_world_t *w, int old_cx, int old_cy) {
    const int dx = w->win_cx - old_cx, dy = w->win_cy - old_cy;
    const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    if (w->win_valid && ax <= 1 && ay <= 1)
        regen_window_slide(w, dx, dy);
    else
        regen_window_full(w);
    w->win_valid = 1;
}

void
pirr_world_sync(pirr_world_t *w, int x, int y, uint64_t turn) {
    assert(w);
    int cx, cy;
    rlk_world_chunk_of(&w->rw, x, y, &cx, &cy);
    const int ncx = cx - PIRR_WINDOW_NCHUNKS / 2;
    const int ncy = cy - PIRR_WINDOW_NCHUNKS / 2;
    if (!w->win_valid || ncx != w->win_cx || ncy != w->win_cy) {
        const int ocx = w->win_cx, ocy = w->win_cy;
        w->win_cx = ncx;
        w->win_cy = ncy;
        regen_window(w, ocx, ocy);
    }
    rlk_world_chunk_visit(&w->chunks, cx, cy, turn);
}

uint64_t
pirr_world_last_visit(const pirr_world_t *w, int wx, int wy) {
    assert(w);
    int cx, cy;
    rlk_world_chunk_of(&w->rw, wx, wy, &cx, &cy);
    uint64_t lv = 0;
    rlk_world_chunk_find(&w->chunks, cx, cy, &lv);
    return lv;
}

int
pirr_world_summary(const pirr_world_t *w, int wx, int wy,
                   pirr_chunk_summary_t *out) {
    assert(w && out);
    int cx, cy;
    rlk_world_chunk_of(&w->rw, wx, wy, &cx, &cy);
    const pirr_chunk_summary_t *s = (const pirr_chunk_summary_t *)
        rlk_world_chunk_find(&w->chunks, cx, cy, NULL);
    if (s) {
        *out = *s;
        return 1;
    }
    compute_chunk_summary(w, cx, cy, out);
    return 0;
}

rlk_err_t
pirr_world_set(pirr_world_t *w, int wx, int wy, rlk_tile_t tile) {
    assert(w);
    rlk_err_t e = rlk_world_set(&w->rw, wx, wy, tile);
    if (e == RLK_OK) {
        rlk_tilemap_set(&w->tm, wx, wy, tile);  /* no-op outside the window */
        /* Keep a stored summary of the affected chunk consistent,
         * preserving its visit clock. */
        int cx, cy;
        rlk_world_chunk_of(&w->rw, wx, wy, &cx, &cy);
        uint64_t lv = 0;
        if (rlk_world_chunk_find(&w->chunks, cx, cy, &lv)) {
            pirr_chunk_summary_t *s =
                rlk_world_chunk_upsert(&w->chunks, cx, cy);
            assert(s);
            compute_chunk_summary(w, cx, cy, s);
            rlk_world_chunk_visit(&w->chunks, cx, cy, lv);
        }
    }
    return e;
}

/* pirr summary section, appended after the rlk section: magic, version,
 * record count, then per stored record (cx, cy, summary field by field,
 * last_visit from the rlk record header). Little-endian via rlk
 * serialize.h, portable across machines. */
#define PSUM_MAGIC   0x5053554Du   /* "PSUM" */
#define PSUM_VERSION 4u

rlk_err_t
pirr_world_save(const pirr_world_t *w, FILE *f) {
    assert(w && f);
    const rlk_err_t e = rlk_world_save(&w->rw, f);
    if (e != RLK_OK)
        return e;
    uint32_t n = 0;
    for (int i = 0; i < w->chunks.cap; i++)
        if (rlk_world_chunks_rec_at(&w->chunks, i)->used)
            n++;
    if (!rlk_serialize_write_u32(f, PSUM_MAGIC) ||
        !rlk_serialize_write_u32(f, PSUM_VERSION) ||
        !rlk_serialize_write_u32(f, n))
        return RLK_E_INVALID;
    for (int i = 0; i < w->chunks.cap; i++) {
        const rlk_world_rec_t *r = rlk_world_chunks_rec_at(&w->chunks, i);
        if (!r->used)
            continue;
        const pirr_chunk_summary_t *s = (const pirr_chunk_summary_t *)
            rlk_world_chunks_payload_at(&w->chunks, i);
        if (!rlk_serialize_write_i32(f, r->cx) ||
            !rlk_serialize_write_i32(f, r->cy))
            return RLK_E_INVALID;
        for (int t = 0; t < PIRR_TILE_COUNT; t++)
            if (!rlk_serialize_write_u16(f, s->tile_counts[t]))
                return RLK_E_INVALID;
        if (!rlk_serialize_write_float(f, s->altitude_min) ||
            !rlk_serialize_write_float(f, s->altitude_max) ||
            !rlk_serialize_write_float(f, s->altitude_mean) ||
            !rlk_serialize_write_float(f, s->humidity_min) ||
            !rlk_serialize_write_float(f, s->humidity_max) ||
            !rlk_serialize_write_float(f, s->humidity_mean) ||
            !rlk_serialize_write_u64(f, r->last_visit))
            return RLK_E_INVALID;
    }
    return RLK_OK;
}

rlk_err_t
pirr_world_load(pirr_world_t *w, FILE *f) {
    assert(w && f);
    /* reset the record table, keeping its caller-owned buffer */
    rlk_world_chunks_init(&w->chunks, w->chunks.seed, w->chunks.cap,
                          w->chunks.rec_size, w->chunks.buf);
    const rlk_err_t e = rlk_world_load(&w->rw, f);
    if (e != RLK_OK)
        return e;
    /* rlk only checks the diff count: validate the tiles before the regen
     * indexes per-kind tables with them (summary counts, tile atlas). */
    for (int i = 0; i < w->rw.ndiffs; i++) {
        const rlk_tile_t t = w->rw.diffs[i].tile;
        if (t.kind >= PIRR_TILE_COUNT ||
            (t.flags & ~PIRR_TILE_FLAG_DEFINED)) {
            w->rw.ndiffs = 0;   /* keep the failed-load invariant */
            return RLK_E_INVALID;
        }
    }
    uint32_t magic, version, n;
    if (!rlk_serialize_read_u32(f, &magic) || magic != PSUM_MAGIC ||
        !rlk_serialize_read_u32(f, &version) || version != PSUM_VERSION ||
        !rlk_serialize_read_u32(f, &n) || n > (uint32_t)w->chunks.cap)
        return RLK_E_INVALID;
    for (uint32_t i = 0; i < n; i++) {
        int32_t cx, cy;
        pirr_chunk_summary_t s;
        uint64_t lv;
        if (!rlk_serialize_read_i32(f, &cx) || !rlk_serialize_read_i32(f, &cy))
            return RLK_E_INVALID;
        for (int t = 0; t < PIRR_TILE_COUNT; t++)
            if (!rlk_serialize_read_u16(f, &s.tile_counts[t]))
                return RLK_E_INVALID;
        if (!rlk_serialize_read_float(f, &s.altitude_min) ||
            !rlk_serialize_read_float(f, &s.altitude_max) ||
            !rlk_serialize_read_float(f, &s.altitude_mean) ||
            !rlk_serialize_read_float(f, &s.humidity_min) ||
            !rlk_serialize_read_float(f, &s.humidity_max) ||
            !rlk_serialize_read_float(f, &s.humidity_mean) ||
            !rlk_serialize_read_u64(f, &lv))
            return RLK_E_INVALID;
        /* visit with the stored clock, then overwrite the payload */
        pirr_chunk_summary_t *p =
            rlk_world_chunk_visit(&w->chunks, (int)cx, (int)cy, lv);
        if (!p)
            return RLK_E_INVALID;   /* table full */
        *p = s;
    }
    regen_window_full(w);
    return RLK_OK;
}

/* Cardinal neighbour offsets (E, W, S, N). */
static const int NB4[4][2] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1} };

/* Spawn predicate over the coarse layer, on field probes only: the tile
 * kind is a pure function of the altitude field (WATER <=> alt <
 * PIRR_SEA_LEVEL, ROCK <=> alt >= PIRR_ROCK_LEVEL, by zone margins), so
 * the fine tile is not needed and the result is identical to a
 * tile-based scan. */
static int
spawn_pred(const rlk_world_t *rw, int wx, int wy, const rlk_tile_t *tile,
           void *data) {
    (void)tile;
    (void)data;
    const float a = rlk_world_field(rw, F_ALT, wx, wy);
    if (a < PIRR_SEA_LEVEL || a >= PIRR_ROCK_LEVEL)
        return 0;               /* water or rock: not enterable land */
    for (int i = 0; i < 4; i++) {
        const float an = rlk_world_field(rw, F_ALT, wx + NB4[i][0],
                                         wy + NB4[i][1]);
        if (fabsf(an - a) > SPAWN_MAX_SLOPE)
            return 0;           /* not flat */
    }
    for (int dy = -SPAWN_WATER_RADIUS; dy <= SPAWN_WATER_RADIUS; dy++)
        for (int dx = -SPAWN_WATER_RADIUS; dx <= SPAWN_WATER_RADIUS; dx++)
            if (rlk_world_field(rw, F_ALT, wx + dx, wy + dy) < PIRR_SEA_LEVEL)
                return 1;       /* water within reach */
    return 0;
}

int
pirr_world_spawn(pirr_world_t *w, int *out_x, int *out_y) {
    assert(w && out_x && out_y);
    const rlk_rect_t area = { -SPAWN_SCAN_HALF, -SPAWN_SCAN_HALF,
                              2 * SPAWN_SCAN_HALF, 2 * SPAWN_SCAN_HALF };
    return rlk_world_find(&w->rw, area, spawn_pred, NULL,
                          out_x, out_y) == RLK_OK;
}

rlk_tile_t
pirr_world_tile_anywhere(const pirr_world_t *w, int x, int y) {
    assert(w);
    const rlk_tile_t *t = pirr_world_tile(w, x, y);
    if (t)
        return *t;
    /* Outside the loaded window (or before the first sync): single-tile
     * evaluation, diffs applied, no state change (the writer skips the
     * vals write out of the fill rect). */
    rlk_tile_t out;
    rlk_world_tile(&w->rw, x, y, &out);
    return out;
}

float
pirr_world_alt_anywhere(const pirr_world_t *w, int x, int y) {
    assert(w);
    const pirr_tile_vals_t *v = pirr_world_vals(w, x, y);
    if (v)
        return v->altitude;
    return rlk_world_field(&w->rw, F_ALT, x, y) * PIRR_ALT_SCALE_M;
}

int
pirr_world_water_adjacent(const pirr_world_t *w, int x, int y) {
    assert(w);
    for (int i = 0; i < 4; i++) {
        const rlk_tile_t *t = rlk_tilemap_get(&w->tm, x + NB4[i][0],
                                              y + NB4[i][1]);
        if (t && t->kind == PIRR_TILE_WATER)
            return 1;
    }
    return 0;
}

