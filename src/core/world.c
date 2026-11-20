#include <assert.h>
#include <float.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#include "rlk.h"
#include "world.h"

/* Sampled field slots. */
enum { F_ALT = 0, F_HUM = 1, F_TMP = 2, PIRR_N_FIELDS };

#define SEA_LEVEL   (PIRR_SEA_LEVEL_M / PIRR_ALT_SCALE_M)  /* field value below which: water */
#define BEACH_LEVEL 0.45f
#define ROCK_LEVEL  0.80f
#define FOREST_HUM  0.55f

/* Spawn scan: rect half-size, max |alt field delta| over the 4-neighbours,
 * and the Chebyshev radius within which water must exist. */
#define SPAWN_SCAN_HALF   128
#define SPAWN_MAX_SLOPE   0.03f
#define SPAWN_WATER_RADIUS 4

/* Zone writer: fills the rlk tile (type = zone index, see world.h) and the
 * continuous side values in the same pass. Tiles probed outside the fill
 * rect (single-tile evaluation, spawn scan) only get the rlk tile. */
static void
write_tile(const rlk_wg_ctx_t *ctx, const void *data, rlk_tile_t *out) {
    const pirr_world_writer_t *d = data;
    const float alt = ctx->field[F_ALT];
    const float hum = ctx->field[F_HUM];
    const float tmpn = ctx->field[F_TMP];

    const int lx = ctx->wx - d->origin_x, ly = ctx->wy - d->origin_y;
    if (lx >= 0 && ly >= 0 && lx < d->w && ly < d->h) {
        pirr_tile_vals_t *v = &d->vals[(size_t)ly * (size_t)d->w + (size_t)lx];
        v->altitude    = alt * PIRR_ALT_SCALE_M;                     /* m */
        v->humidity    = hum;
        /* Latitude from absolute world Y: values stay a pure function of
         * (seed, wx, wy), independent of any window or chunk size. */
        v->temperature = 18.0f - 22.0f * ((float)ctx->wy / 512.0f)
                       + (tmpn - 0.5f) * 4.0f;                         /* deg C */
        /* Sampled FBM fields are in [0,1) by construction (rlk/wg.h
         * field-range contract), and hum*(1-0.5*alt) stays in [0,1) too:
         * no clamp needed. */
        v->fertility   = hum * (1.0f - 0.5f * alt);
        v->cover       = hum;
    }

    out->type    = ctx->zone;   /* zone order == pirr_tile_type_t */
    out->variant = (uint8_t)(rlk_wg_rand(ctx->wg, ctx->wx, ctx->wy, 99) * 3.0f);
}

/* Floor division (C truncates toward zero; chunk coords need floor). */
static int
chunk_of(int v) {
    int q = v / PIRR_CHUNK, r = v % PIRR_CHUNK;
    return (r != 0 && v < 0) ? q - 1 : q;
}

/* Bounded per-chunk summary table over the caller's sum_buf: open
 * addressing by hash of (seed, cx, cy), linear probing, no deletion. */
static uint32_t
sum_slot(const pirr_world_t *w, int cx, int cy) {
    return (uint32_t)(rlk_hash_at(w->seed, cx, cy, 77) & (PIRR_SUM_CAP - 1));
}

static pirr_chunk_rec_t *
sum_find(const pirr_world_t *w, int cx, int cy) {
    const uint32_t start = sum_slot(w, cx, cy);
    for (int n = 0; n < PIRR_SUM_CAP; n++) {
        pirr_chunk_rec_t *r = &w->sum_buf[(start + (uint32_t)n) & (PIRR_SUM_CAP - 1)];
        if (!r->used)
            return NULL;                    /* empty slot: not stored */
        if (r->cx == cx && r->cy == cy)
            return r;
    }
    return NULL;                            /* table full */
}

static pirr_chunk_rec_t *
sum_upsert(pirr_world_t *w, int cx, int cy) {
    const uint32_t start = sum_slot(w, cx, cy);
    for (int n = 0; n < PIRR_SUM_CAP; n++) {
        pirr_chunk_rec_t *r = &w->sum_buf[(start + (uint32_t)n) & (PIRR_SUM_CAP - 1)];
        if (!r->used) {
            r->cx = cx;
            r->cy = cy;
            r->used = 1;
            memset(&r->sum, 0, sizeof r->sum);
            return r;
        }
        if (r->cx == cx && r->cy == cy)
            return r;
    }
    return NULL;                            /* table full: not stored */
}

/* Aggregate the summary of chunk (cx, cy). A chunk inside the loaded
 * window is read from the window buffers (tm.tiles + vals, post-diff)
 * filled by the last regen_window: same values, accumulated in the same
 * row-major order, so the result is bit-identical to evaluating the pure
 * world (diffs applied) tile by tile. Out-of-window chunks use that pure
 * path. last_visit is left zeroed; the caller owns it. */
static void
compute_chunk_summary(const pirr_world_t *w, int cx, int cy,
                      pirr_chunk_summary_t *out) {
    const int ox = cx * PIRR_CHUNK, oy = cy * PIRR_CHUNK;
    const int in_win =
        cx >= w->win_cx && cx < w->win_cx + PIRR_WINDOW_CX &&
        cy >= w->win_cy && cy < w->win_cy + PIRR_WINDOW_CY;
    pirr_chunk_summary_t s;
    memset(&s, 0, sizeof s);
    s.alt_min = s.hum_min = FLT_MAX;
    s.alt_max = s.hum_max = -FLT_MAX;
    float alt_sum = 0.0f, hum_sum = 0.0f;
    for (int dy = 0; dy < PIRR_CHUNK; dy++)
        for (int dx = 0; dx < PIRR_CHUNK; dx++) {
            const int wx = ox + dx, wy = oy + dy;
            int type;
            float a, h;
            if (in_win) {
                const int i = rlk_tilemap_index(&w->tm, wx, wy);
                assert(i >= 0);
                type = w->tm.tiles[i].type;
                a = w->vals[i].altitude;
                h = w->vals[i].humidity;
            } else {
                rlk_tile_t t;
                rlk_world_tile(&w->rw, wx, wy, &t);
                type = t.type;
                a = rlk_world_field(&w->rw, F_ALT, wx, wy) * PIRR_ALT_SCALE_M;
                h = rlk_world_field(&w->rw, F_HUM, wx, wy);
            }
            assert(type < PIRR_TILE_COUNT);
            s.tiles[type]++;
            if (a < s.alt_min) s.alt_min = a;
            if (a > s.alt_max) s.alt_max = a;
            if (h < s.hum_min) s.hum_min = h;
            if (h > s.hum_max) s.hum_max = h;
            alt_sum += a;
            hum_sum += h;
        }
    s.alt_mean = alt_sum / (float)(PIRR_CHUNK * PIRR_CHUNK);
    s.hum_mean = hum_sum / (float)(PIRR_CHUNK * PIRR_CHUNK);
    *out = s;
}

void
pirr_world_init(pirr_world_t *w, uint64_t seed,
                rlk_tile_t *tile_buf, pirr_tile_vals_t *vals_buf,
                pirr_chunk_rec_t *sum_buf) {
    assert(w && tile_buf && vals_buf && sum_buf);

    *w = (pirr_world_t){0};
    w->seed = seed;
    w->vals = vals_buf;
    w->sum_buf = sum_buf;
    for (int i = 0; i < PIRR_SUM_CAP; i++)
        sum_buf[i].used = 0;

    rlk_wg_t *wg = &w->rw.wg;
    wg->seed = seed;
    wg->nsampled = PIRR_N_FIELDS;
    wg->fields[F_ALT] = (rlk_wg_field_t){ .kind = RLK_WG_FBM, .salt = 11, .octaves = 4, .freq = 0.08f, .gain = 0.5f };
    wg->fields[F_HUM] = (rlk_wg_field_t){ .kind = RLK_WG_FBM, .salt = 23, .octaves = 4, .freq = 0.11f, .gain = 0.5f };
    wg->fields[F_TMP] = (rlk_wg_field_t){ .kind = RLK_WG_FBM, .salt = 37, .octaves = 2, .freq = 0.25f, .gain = 0.5f };

    wg->naxes = 2;
    wg->axes[0] = (rlk_wg_axis_t){ .slot = F_ALT, .jitter_slot = RLK_WG_NONE, .jitter_amp = 0.0f };
    wg->axes[1] = (rlk_wg_axis_t){ .slot = F_HUM, .jitter_slot = F_TMP,    .jitter_amp = 0.03f };

    /* Zones in pirr_tile_type_t order; classification picks the largest
     * margin, so overlapping boxes are fine. */
    wg->nzones = PIRR_TILE_COUNT;
    for (int i = 0; i < PIRR_TILE_COUNT; i++) {
        rlk_wg_zone_t *z = &wg->zones[i];
        z->write = write_tile;
        z->data  = &w->writer;
        for (int a = 0; a < RLK_WG_MAX_AXES; a++) {
            z->lo[a] = -RLK_WG_AXIS_UNBOUNDED;
            z->hi[a] =  RLK_WG_AXIS_UNBOUNDED;
        }
    }
    wg->zones[PIRR_TILE_WATER].hi[0]  = SEA_LEVEL;
    wg->zones[PIRR_TILE_SAND].lo[0]   = SEA_LEVEL;
    wg->zones[PIRR_TILE_SAND].hi[0]   = BEACH_LEVEL;
    wg->zones[PIRR_TILE_GRASS].lo[0]  = BEACH_LEVEL;
    wg->zones[PIRR_TILE_GRASS].hi[0]  = ROCK_LEVEL;
    wg->zones[PIRR_TILE_GRASS].hi[1]  = FOREST_HUM;
    wg->zones[PIRR_TILE_FOREST].lo[0] = BEACH_LEVEL;
    wg->zones[PIRR_TILE_FOREST].hi[0] = ROCK_LEVEL;
    wg->zones[PIRR_TILE_FOREST].lo[1] = FOREST_HUM;
    wg->zones[PIRR_TILE_ROCK].lo[0]   = ROCK_LEVEL;

    wg->inside_scale = 0.05f;
    wg->border_width = 0.05f;

    rlk_world_init(&w->rw, PIRR_CHUNK, w->diff_buf, PIRR_DIFF_CAP);

    rlk_tilemap_init(&w->tm, PIRR_WINDOW_W, PIRR_WINDOW_H, tile_buf,
                     (size_t)PIRR_WINDOW_W * PIRR_WINDOW_H * sizeof(rlk_tile_t));
    w->win_cx = 0;
    w->win_cy = 0;
    pirr_world_sync(w, 0, 0, 0);
}

/* Diffs over the whole window + summaries of the chunks entering it, read
 * from the fresh window buffers (bit-identical to pure evaluation). Chunks
 * that already have a record keep it: pirr_world_set keeps records
 * consistent on diffs, so a stored summary is always current, last_visit
 * included. Shared by both regen paths. */
static void
regen_window_finish(pirr_world_t *w) {
    /* Recorded diffs are applied on every (re)generation of the window. */
    for (int i = 0; i < w->rw.ndiffs; i++) {
        const rlk_world_diff_t *d = &w->rw.diffs[i];
        rlk_tilemap_set(&w->tm, d->wx, d->wy, d->tile);
    }
    for (int cy = w->win_cy; cy < w->win_cy + PIRR_WINDOW_CY; cy++)
        for (int cx = w->win_cx; cx < w->win_cx + PIRR_WINDOW_CX; cx++) {
            if (sum_find(w, cx, cy))
                continue;
            pirr_chunk_rec_t *r = sum_upsert(w, cx, cy);
            if (!r)
                continue;   /* table full: computed on demand instead */
            compute_chunk_summary(w, cx, cy, &r->sum);
        }
}

/* Full (re)generation of the loaded window at the current win_cx/win_cy. */
static void
regen_window_full(pirr_world_t *w) {
    const int ox = w->win_cx * PIRR_CHUNK, oy = w->win_cy * PIRR_CHUNK;
    w->tm.origin_x = ox;
    w->tm.origin_y = oy;
    w->writer = (pirr_world_writer_t){ .vals = w->vals, .w = PIRR_WINDOW_W,
                                       .h = PIRR_WINDOW_H,
                                       .origin_x = ox, .origin_y = oy };
    rlk_wg_fill(&w->rw.wg, ox, oy, &w->tm);
    regen_window_finish(w);
}

/* Slide the window by (dx, dy) chunks, |dx|,|dy| <= 1: shift the kept
 * tiles/values in place, then fill only the entering band(s) through a
 * scratch band tilemap. Bit-identical to a full regen: the world is a pure
 * function of (seed, wx, wy) and regen_window_finish re-applies the diffs. */
static void
regen_window_slide(pirr_world_t *w, int dx, int dy) {
    const int ox = w->win_cx * PIRR_CHUNK, oy = w->win_cy * PIRR_CHUNK;
    const int sx = dx * PIRR_CHUNK, sy = dy * PIRR_CHUNK;  /* buffer shift */
    const int W = PIRR_WINDOW_W, H = PIRR_WINDOW_H;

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

    /* Entering bands, filled through a scratch band tilemap (32x96 and
     * 96x32 have the same entry count) and copied in with a stride. A
     * diagonal slide fills the corner twice; both fills compute the same
     * pure function, so the result is identical. */
    rlk_tile_t band_t[PIRR_CHUNK * PIRR_WINDOW_H];
    pirr_tile_vals_t band_v[PIRR_CHUNK * PIRR_WINDOW_H];
    if (dx != 0) {
        const int col0 = dx > 0 ? W - PIRR_CHUNK : 0;
        const int box = ox + col0;
        rlk_tilemap_t bt = { .w = PIRR_CHUNK, .h = H, .origin_x = box,
                             .origin_y = oy, .tiles = band_t };
        w->writer = (pirr_world_writer_t){ .vals = band_v, .w = PIRR_CHUNK,
                                           .h = H, .origin_x = box,
                                           .origin_y = oy };
        rlk_wg_fill(&w->rw.wg, box, oy, &bt);
        for (int by = 0; by < H; by++) {
            memcpy(&w->tm.tiles[(size_t)(by * W + col0)],
                   &band_t[(size_t)(by * PIRR_CHUNK)],
                   PIRR_CHUNK * sizeof(rlk_tile_t));
            memcpy(&w->vals[(size_t)(by * W + col0)],
                   &band_v[(size_t)(by * PIRR_CHUNK)],
                   PIRR_CHUNK * sizeof(pirr_tile_vals_t));
        }
    }
    if (dy != 0) {
        const int row0 = dy > 0 ? H - PIRR_CHUNK : 0;
        const int boy = oy + row0;
        rlk_tilemap_t bt = { .w = W, .h = PIRR_CHUNK, .origin_x = ox,
                             .origin_y = boy, .tiles = band_t };
        w->writer = (pirr_world_writer_t){ .vals = band_v, .w = W,
                                           .h = PIRR_CHUNK, .origin_x = ox,
                                           .origin_y = boy };
        rlk_wg_fill(&w->rw.wg, ox, boy, &bt);
        for (int by = 0; by < PIRR_CHUNK; by++) {
            memcpy(&w->tm.tiles[(size_t)((row0 + by) * W)],
                   &band_t[(size_t)(by * W)], W * sizeof(rlk_tile_t));
            memcpy(&w->vals[(size_t)((row0 + by) * W)],
                   &band_v[(size_t)(by * W)], W * sizeof(pirr_tile_vals_t));
        }
    }
    w->writer = (pirr_world_writer_t){ .vals = w->vals, .w = W, .h = H,
                                       .origin_x = ox, .origin_y = oy };
    regen_window_finish(w);
}

/* (Re)generate the loaded window at the current win_cx/win_cy: a slide of at
 * most one chunk per axis reuses the overlapping tiles (partial fill, ~3x
 * less fill work); anything else is a full regen. */
static void
regen_window(pirr_world_t *w, int old_cx, int old_cy) {
    const int dx = w->win_cx - old_cx, dy = w->win_cy - old_cy;
    const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    if (w->win_valid && ax <= 1 && ay <= 1 && (dx != 0 || dy != 0))
        regen_window_slide(w, dx, dy);
    else
        regen_window_full(w);
    w->win_valid = 1;
}

void
pirr_world_sync(pirr_world_t *w, int x, int y, uint64_t turn) {
    assert(w);
    const int ncx = chunk_of(x) - PIRR_WINDOW_CX / 2;
    const int ncy = chunk_of(y) - PIRR_WINDOW_CY / 2;
    if (ncx != w->win_cx || ncy != w->win_cy) {
        const int ocx = w->win_cx, ocy = w->win_cy;
        w->win_cx = ncx;
        w->win_cy = ncy;
        regen_window(w, ocx, ocy);
    }
    /* Visit timestamp on the chunk containing (x, y). */
    pirr_chunk_rec_t *r = sum_find(w, chunk_of(x), chunk_of(y));
    if (r)
        r->sum.last_visit = turn;
}

rlk_err_t
pirr_world_set(pirr_world_t *w, int wx, int wy, rlk_tile_t tile) {
    assert(w);
    rlk_err_t e = rlk_world_set(&w->rw, wx, wy, tile);
    if (e == RLK_OK) {
        rlk_tilemap_set(&w->tm, wx, wy, tile);  /* no-op outside the window */
        /* Keep a stored summary of the affected chunk consistent. */
        const int cx = chunk_of(wx), cy = chunk_of(wy);
        pirr_chunk_rec_t *r = sum_find(w, cx, cy);
        if (r) {
            const uint64_t lv = r->sum.last_visit;
            compute_chunk_summary(w, cx, cy, &r->sum);
            r->sum.last_visit = lv;
        }
    }
    return e;
}

/* pirr save section, appended after the rlk section: magic, version,
 * record count, then per stored record (cx, cy, summary). Native-endian,
 * same-machine. */
#define PSAVE_MAGIC   0x5053554Du   /* "PSUM" */
#define PSAVE_VERSION 1u

static int
write_all(FILE *f, const void *p, size_t n) {
    return fwrite(p, 1, n, f) == n;
}

static int
read_all(FILE *f, void *p, size_t n) {
    return fread(p, 1, n, f) == n;
}

rlk_err_t
pirr_world_save(const pirr_world_t *w, FILE *f) {
    assert(w && f);
    const rlk_err_t e = rlk_world_save(&w->rw, f);
    if (e != RLK_OK)
        return e;
    uint32_t n = 0;
    for (int i = 0; i < PIRR_SUM_CAP; i++)
        if (w->sum_buf[i].used)
            n++;
    const uint32_t magic = PSAVE_MAGIC, version = PSAVE_VERSION;
    if (!write_all(f, &magic, sizeof magic) ||
        !write_all(f, &version, sizeof version) ||
        !write_all(f, &n, sizeof n))
        return RLK_E_INVALID;
    for (int i = 0; i < PIRR_SUM_CAP; i++) {
        const pirr_chunk_rec_t *r = &w->sum_buf[i];
        if (!r->used)
            continue;
        const int32_t cx = r->cx, cy = r->cy;
        if (!write_all(f, &cx, sizeof cx) ||
            !write_all(f, &cy, sizeof cy) ||
            !write_all(f, &r->sum, sizeof r->sum))
            return RLK_E_INVALID;
    }
    return RLK_OK;
}

rlk_err_t
pirr_world_load(pirr_world_t *w, FILE *f) {
    assert(w && f);
    for (int i = 0; i < PIRR_SUM_CAP; i++)
        w->sum_buf[i].used = 0;
    const rlk_err_t e = rlk_world_load(&w->rw, f);
    if (e != RLK_OK)
        return e;
    uint32_t magic, version, n;
    if (!read_all(f, &magic, sizeof magic) || magic != PSAVE_MAGIC ||
        !read_all(f, &version, sizeof version) || version != PSAVE_VERSION ||
        !read_all(f, &n, sizeof n) || n > (uint32_t)PIRR_SUM_CAP)
        return RLK_E_INVALID;
    for (uint32_t i = 0; i < n; i++) {
        int32_t cx, cy;
        pirr_chunk_summary_t s;
        if (!read_all(f, &cx, sizeof cx) ||
            !read_all(f, &cy, sizeof cy) ||
            !read_all(f, &s, sizeof s))
            return RLK_E_INVALID;
        pirr_chunk_rec_t *r = sum_upsert(w, (int)cx, (int)cy);
        if (!r)
            return RLK_E_INVALID;
        r->sum = s;
    }
    regen_window_full(w);   /* re-apply the diffs; refreshes the window
                             * chunks' summaries, keeps the loaded
                             * last_visit values */
    return RLK_OK;
}

int
pirr_world_summary(const pirr_world_t *w, int wx, int wy,
                   pirr_chunk_summary_t *out) {
    assert(w && out);
    const int cx = chunk_of(wx), cy = chunk_of(wy);
    const pirr_chunk_rec_t *r = sum_find(w, cx, cy);
    if (r) {
        *out = r->sum;
        return 1;
    }
    compute_chunk_summary(w, cx, cy, out);   /* on demand, not stored */
    return 0;
}

/* Spawn scan over the macro layer, on field probes only: the tile type is a
 * pure function of the altitude field (WATER <=> alt < SEA_LEVEL, ROCK <=>
 * alt >= ROCK_LEVEL, by zone margins), so single-tile evaluation is not
 * needed and the result is identical to a tile-based scan. Same row-major
 * order over the same rect as the old rlk_world_find call. */
int
pirr_world_spawn(pirr_world_t *w, int *out_x, int *out_y) {
    assert(w && out_x && out_y);
    static const int nb[4][2] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1} };
    for (int y = -SPAWN_SCAN_HALF; y < SPAWN_SCAN_HALF; y++)
        for (int x = -SPAWN_SCAN_HALF; x < SPAWN_SCAN_HALF; x++) {
            const float a = rlk_world_field(&w->rw, F_ALT, x, y);
            if (a < SEA_LEVEL || a >= ROCK_LEVEL)
                continue;           /* water or rock: not enterable land */
            int flat = 1;
            for (int i = 0; i < 4 && flat; i++)
                if (fabsf(rlk_world_field(&w->rw, F_ALT,
                                          x + nb[i][0], y + nb[i][1]) - a)
                    > SPAWN_MAX_SLOPE)
                    flat = 0;
            if (!flat)
                continue;
            for (int dy = -SPAWN_WATER_RADIUS; dy <= SPAWN_WATER_RADIUS; dy++)
                for (int dx = -SPAWN_WATER_RADIUS; dx <= SPAWN_WATER_RADIUS; dx++)
                    if (rlk_world_field(&w->rw, F_ALT, x + dx, y + dy)
                        < SEA_LEVEL) {
                        *out_x = x;
                        *out_y = y;
                        return 1;
                    }
        }
    return 0;
}

const pirr_tile_vals_t *
pirr_world_vals(const pirr_world_t *w, int x, int y) {
    assert(w);
    /* The vals grid is a parallel layer over the window tilemap lattice. */
    int i = rlk_tilemap_index(&w->tm, x, y);
    return i < 0 ? NULL : &w->vals[(size_t)i];
}

/* Continuous field by index: 0=altitude 1=humidity 2=temperature
 * 3=fertility 4=cover (the member order of pirr_tile_vals_t). */
static float
vals_field(const pirr_tile_vals_t *v, int f) {
    switch (f) {
    case 0:  return v->altitude;
    case 1:  return v->humidity;
    case 2:  return v->temperature;
    case 3:  return v->fertility;
    default: return v->cover;
    }
}

void
pirr_world_metrics(const pirr_world_t *w, pirr_metrics_t *out,
                   pirr_metrics_scratch_t *scr) {
    assert(w && out && scr);
    const int W = w->tm.w, H = w->tm.h;
    const int n = W * H;
    assert(W <= PIRR_WINDOW_W && H <= PIRR_WINDOW_H);

    /* Type stream + the rlk_stats_raster bundle over it. */
    for (int i = 0; i < n; i++)
        scr->stream[i] = w->tm.tiles[i].type;
    rlk_stats_raster(scr->stream, W, H, PIRR_TILE_COUNT, &out->raster, scr->ws);

    memset(out->tiles, 0, sizeof(out->tiles));
    for (int i = 0; i < n; i++)
        out->tiles[scr->stream[i]]++;
    out->water_frac = (float)out->tiles[PIRR_TILE_WATER] / (float)n;
    out->land_frac = (float)(n - out->tiles[PIRR_TILE_WATER]) / (float)n;

    /* Per-field min/max/mean/Moran over the continuous values. */
    pirr_field_stats_t *fs[5] = { &out->alt, &out->hum, &out->temp,
                                  &out->fert, &out->cover };
    for (int f = 0; f < 5; f++) {
        float mn = FLT_MAX, mx = -FLT_MAX, sum = 0.0f;
        for (int i = 0; i < n; i++) {
            float v = vals_field(&w->vals[i], f);
            scr->fgrid[i] = v;
            if (v < mn) mn = v;
            if (v > mx) mx = v;
            sum += v;
        }
        fs[f]->min = mn;
        fs[f]->max = mx;
        fs[f]->mean = sum / (float)n;
        fs[f]->moran = rlk_stats_moran_i(scr->fgrid, W, H);
    }

    /* Walkable connectivity: 4-conn components of the enterable mask. */
    for (int t = 0; t < PIRR_TILE_COUNT; t++)
        scr->wflags[t] = (uint8_t)pirr_tile_enterable((uint8_t)t);
    rlk_tile_props_t props = { .flags = scr->wflags, .ntypes = PIRR_TILE_COUNT };
    rlk_mask_t m = { .lattice = rlk_tilemap_lattice(&w->tm),
                     .weights = scr->wbuf };
    const rlk_err_t me = rlk_mask_from_tilemap(&m, &w->tm, &props, 1, NULL);
    assert(me == RLK_OK);   /* no call inside assert (NDEBUG safety) */
    out->n_components = rlk_mask_components(&m, scr->labels, scr->fstack);
    int *hist = scr->fstack;   /* free once rlk_mask_components has returned */
    memset(hist, 0, (size_t)(out->n_components + 1) * sizeof(int));
    for (int i = 0; i < n; i++)
        if (scr->labels[i] > 0)
            hist[scr->labels[i]]++;
    out->largest_component = 0;
    for (int c = 1; c <= out->n_components; c++)
        if (hist[c] > out->largest_component)
            out->largest_component = hist[c];
}

int
pirr_metrics_plausible(const pirr_world_t *w, const pirr_metrics_t *m) {
    assert(w && m);
    const int n = w->tm.w * w->tm.h;
    const float eps = 1e-6f;
    if (!(m->water_frac > 0.0f) || !(m->land_frac > 0.0f))
        return 0;
    const float frac_sum = m->water_frac + m->land_frac;
    if (frac_sum < 1.0f - eps || frac_sum > 1.0f + eps)
        return 0;
    const float max_ent = log2f((float)PIRR_TILE_COUNT);
    if (!(m->raster.entropy > 0.0f) || m->raster.entropy > max_ent + eps)
        return 0;
    if (m->raster.edge_frac < 0.0f || m->raster.edge_frac > 1.0f + eps)
        return 0;
    if (m->raster.pair_entropy < 0.0f
        || m->raster.pair_entropy > 2.0f * max_ent + eps)
        return 0;
    if (m->raster.n_patches < 1 || m->raster.n_patches > n
        || m->raster.lzss_bits <= 0 || !(m->raster.compress_ratio > 0.0f))
        return 0;
    const pirr_field_stats_t *fs[5] = { &m->alt, &m->hum, &m->temp,
                                        &m->fert, &m->cover };
    for (int f = 0; f < 5; f++) {
        if (!(fs[f]->min <= fs[f]->mean && fs[f]->mean <= fs[f]->max))
            return 0;
        if (fs[f]->moran < -1.0f - eps || fs[f]->moran > 1.0f + eps)
            return 0;
    }
    if (m->alt.min < 0.0f || m->alt.max > PIRR_ALT_SCALE_M + 1e-3f
        || m->hum.min < 0.0f || m->hum.max > 1.0f + eps
        || m->fert.min < 0.0f || m->fert.max > 1.0f + eps
        || m->cover.min < 0.0f || m->cover.max > 1.0f + eps)
        return 0;
    const long walkable = n - m->tiles[PIRR_TILE_WATER];
    if (m->n_components < 1 || m->n_components > walkable)
        return 0;
    /* One walkable component must cover at least 1% of the window, else the
     * spawn neighbourhood is a puddle. */
    if (m->largest_component < n / 100 || m->largest_component > walkable)
        return 0;
    return 1;
}
