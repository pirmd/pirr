#include <assert.h>
#include <math.h>
#include <stddef.h>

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

void
pirr_world_init(pirr_world_t *w, uint64_t seed,
                rlk_tile_t *tile_buf, pirr_tile_vals_t *vals_buf) {
    assert(w && tile_buf && vals_buf);

    *w = (pirr_world_t){0};
    w->seed = seed;
    w->vals = vals_buf;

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
    pirr_world_sync(w, 0, 0);
}

/* (Re)generate the loaded window at the current win_cx/win_cy and apply
 * the recorded diffs on top. */
static void
regen_window(pirr_world_t *w) {
    const int ox = w->win_cx * PIRR_CHUNK, oy = w->win_cy * PIRR_CHUNK;
    w->tm.origin_x = ox;
    w->tm.origin_y = oy;
    w->writer = (pirr_world_writer_t){ .vals = w->vals, .w = PIRR_WINDOW_W,
                                       .h = PIRR_WINDOW_H,
                                       .origin_x = ox, .origin_y = oy };
    rlk_wg_fill(&w->rw.wg, ox, oy, &w->tm);
    /* Recorded diffs are applied on every (re)generation of the window. */
    for (int i = 0; i < w->rw.ndiffs; i++) {
        const rlk_world_diff_t *d = &w->rw.diffs[i];
        rlk_tilemap_set(&w->tm, d->wx, d->wy, d->tile);
    }
}

void
pirr_world_sync(pirr_world_t *w, int x, int y) {
    assert(w);
    const int ncx = chunk_of(x) - PIRR_WINDOW_CX / 2;
    const int ncy = chunk_of(y) - PIRR_WINDOW_CY / 2;
    if (ncx == w->win_cx && ncy == w->win_cy)
        return;
    w->win_cx = ncx;
    w->win_cy = ncy;
    regen_window(w);
}

rlk_err_t
pirr_world_set(pirr_world_t *w, int wx, int wy, rlk_tile_t tile) {
    assert(w);
    rlk_err_t e = rlk_world_set(&w->rw, wx, wy, tile);
    if (e == RLK_OK)
        rlk_tilemap_set(&w->tm, wx, wy, tile);  /* no-op outside the window */
    return e;
}

rlk_err_t
pirr_world_save(const pirr_world_t *w, FILE *f) {
    assert(w && f);
    return rlk_world_save(&w->rw, f);
}

rlk_err_t
pirr_world_load(pirr_world_t *w, FILE *f) {
    assert(w && f);
    rlk_err_t e = rlk_world_load(&w->rw, f);
    if (e == RLK_OK)
        regen_window(w);   /* re-apply the loaded diffs to the window */
    return e;
}

/* Spawn predicate: enterable land (no rock), locally flat, water nearby. */
static int
spawn_pred(const rlk_world_t *rw, int wx, int wy, const rlk_tile_t *t,
           void *data) {
    (void)data;
    if (!pirr_tile_enterable(t->type) || t->type == PIRR_TILE_ROCK)
        return 0;
    const float a = rlk_world_field(rw, F_ALT, wx, wy);
    static const int nb[4][2] = { {1, 0}, {-1, 0}, {0, 1}, {0, -1} };
    for (int i = 0; i < 4; i++)
        if (fabsf(rlk_world_field(rw, F_ALT, wx + nb[i][0], wy + nb[i][1]) - a)
            > SPAWN_MAX_SLOPE)
            return 0;
    for (int dy = -SPAWN_WATER_RADIUS; dy <= SPAWN_WATER_RADIUS; dy++)
        for (int dx = -SPAWN_WATER_RADIUS; dx <= SPAWN_WATER_RADIUS; dx++) {
            rlk_tile_t nt;
            rlk_world_tile(rw, wx + dx, wy + dy, &nt);
            if (nt.type == PIRR_TILE_WATER)
                return 1;
        }
    return 0;
}

int
pirr_world_spawn(pirr_world_t *w, int *out_x, int *out_y) {
    assert(w && out_x && out_y);
    rlk_rect_t area = { .x = -SPAWN_SCAN_HALF, .y = -SPAWN_SCAN_HALF,
                        .w = 2 * SPAWN_SCAN_HALF, .h = 2 * SPAWN_SCAN_HALF };
    return rlk_world_find(&w->rw, area, spawn_pred, NULL, out_x, out_y) == RLK_OK;
}

const pirr_tile_vals_t *
pirr_world_vals(const pirr_world_t *w, int x, int y) {
    assert(w);
    /* The vals grid is a parallel layer over the window tilemap lattice. */
    int i = rlk_tilemap_index(&w->tm, x, y);
    return i < 0 ? NULL : &w->vals[(size_t)i];
}
