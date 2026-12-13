#include <assert.h>

#include "item.h"

/* Fertility at/above which grass/sand grows edible plants. */
#define BERRY_FERT_MIN 0.45f

/* Tile forage roll salts (rlk_hash_at): separate the yield and fell
 * rolls of the same tile. */
#define TILE_YIELD_SALT 55
#define TILE_FELL_SALT  56

static const pirr_item_t item_tpl[PIRR_ITEM_COUNT] = {
    [PIRR_ITEM_BERRY]  = { PIRR_ITEM_BERRY,  0.2f, 0.20f },
    [PIRR_ITEM_BRANCH] = { PIRR_ITEM_BRANCH, 1.5f, 0.0f  },
    [PIRR_ITEM_STONE]  = { PIRR_ITEM_STONE,  2.0f, 0.0f  },
};

pirr_item_t
pirr_item_make(uint8_t kind) {
    assert(kind < PIRR_ITEM_COUNT);
    return item_tpl[kind];
}

/* One deterministic roll per tile decides what grows / lies there. */
int
pirr_tile_yield(const pirr_world_t *w, int x, int y,
                pirr_item_t *out, int cap) {
    assert(w && out && cap > 0);
    const rlk_tile_t *t = rlk_tilemap_get(&w->tm, x, y);
    if (!t || (t->flags & PIRR_TILE_FLAG_HARVESTED))
        return 0;
    const pirr_tile_vals_t *v = pirr_world_vals(w, x, y);
    const uint64_t roll = rlk_hash_at(w->seed, x, y, TILE_YIELD_SALT);
    int kind = -1, count = 0;
    if (t->kind == PIRR_TILE_ROCK) {
        kind = PIRR_ITEM_STONE;
        count = 1 + (int)(roll % 2u);
    } else if ((t->kind == PIRR_TILE_GRASS || t->kind == PIRR_TILE_SAND)
               && v && v->fertility >= BERRY_FERT_MIN) {
        kind = PIRR_ITEM_BERRY;
        count = 1 + (int)(roll % 3u);
    }
    if (kind < 0)
        return 0;
    if (count > cap)
        count = cap;
    for (int i = 0; i < count; i++)
        out[i] = pirr_item_make((uint8_t)kind);
    return count;
}

int
pirr_tile_fell(const pirr_world_t *w, int x, int y,
               pirr_item_t *out, int cap) {
    assert(w && out && cap > 0);
    const rlk_tile_t *t = rlk_tilemap_get(&w->tm, x, y);
    if (!t || t->kind != PIRR_TILE_FOREST)
        return 0;
    const uint64_t roll = rlk_hash_at(w->seed, x, y, TILE_FELL_SALT);
    int count = 1 + (int)(roll % 2u);
    if (count > cap)
        count = cap;
    for (int i = 0; i < count; i++)
        out[i] = pirr_item_make(PIRR_ITEM_BRANCH);
    return count;
}
