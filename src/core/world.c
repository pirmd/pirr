#include <assert.h>
#include <stddef.h>

#include "rlk.h"
#include "world.h"

/* Sampled field slots. */
enum { F_ALT = 0, F_HUM = 1, F_TMP = 2, PIRR_N_FIELDS };

#define SEA_LEVEL   0.40f   /* altitude field value below which: water */
#define BEACH_LEVEL 0.45f
#define ROCK_LEVEL  0.80f
#define FOREST_HUM  0.55f

/* Zone writer: fills the rlk tile (type = zone index, see world.h) and the
 * continuous side values in the same pass. */
static void
write_tile(const rlk_wg_ctx_t *ctx, const void *data, rlk_tile_t *out) {
    const pirr_world_writer_t *d = data;
    const float alt = ctx->field[F_ALT];
    const float hum = ctx->field[F_HUM];
    const float tmpn = ctx->field[F_TMP];

    pirr_tile_vals_t *v = &d->vals[(size_t)ctx->wy * (size_t)d->w + (size_t)ctx->wx];
    v->altitude    = alt * 1200.0f;                                  /* m */
    v->humidity    = hum;
    /* Latitude from absolute world Y: values stay a pure function of
     * (seed, wx, wy), independent of any map or chunk size. */
    v->temperature = 18.0f - 22.0f * ((float)ctx->wy / 512.0f)
                   + (tmpn - 0.5f) * 4.0f;                             /* deg C */
    /* Sampled FBM fields are in [0,1) by construction (rlk/wg.h field-range
     * contract), and hum*(1-0.5*alt) stays in [0,1) too: no clamp needed. */
    v->fertility   = hum * (1.0f - 0.5f * alt);
    v->cover       = hum;

    out->type    = ctx->zone;   /* zone order == pirr_tile_type_t */
    out->variant = (uint8_t)(rlk_wg_rand(ctx->wg, ctx->wx, ctx->wy, 99) * 3.0f);
}

void
pirr_world_init(pirr_world_t *w, uint64_t seed,
                rlk_tile_t *tile_buf, pirr_tile_vals_t *vals_buf) {
    assert(w && tile_buf && vals_buf);

    *w = (pirr_world_t){0};
    w->seed = seed;
    w->vals = vals_buf;
    w->writer = (pirr_world_writer_t){ .vals = vals_buf, .w = PIRR_WORLD_W };

    rlk_wg_t *wg = &w->wg;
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

    rlk_wg_init(wg);

    rlk_tilemap_init(&w->tm, PIRR_WORLD_W, PIRR_WORLD_H, tile_buf,
                     (size_t)PIRR_WORLD_W * PIRR_WORLD_H * sizeof(rlk_tile_t));
    rlk_wg_fill(wg, 0, 0, &w->tm);
}

const pirr_tile_vals_t *
pirr_world_vals(const pirr_world_t *w, int x, int y) {
    assert(w);
    /* The vals grid is a parallel layer over the tilemap lattice. */
    int i = rlk_tilemap_index(&w->tm, x, y);
    return i < 0 ? NULL : &w->vals[(size_t)i];
}
