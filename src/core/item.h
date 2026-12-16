#ifndef PIRR_ITEM_H
#define PIRR_ITEM_H

/* Items: templates and the tile -> items bridges (yield, fell). */

#include <stdint.h>

#include "world.h"   /* pirr_world_t */

typedef enum {
    PIRR_ITEM_BERRY = 0,
    PIRR_ITEM_BRANCH,
    PIRR_ITEM_STONE,
    PIRR_ITEM_COUNT
} pirr_item_kind_t;

typedef struct {
    uint8_t kind;      /* pirr_item_kind_t */
    float   mass_kg;
    float   nutrition; /* hunger restored when eaten, 0 = not edible */
} pirr_item_t;

/* pirr_item_name returns the display name of an item kind; "unknown"
 * outside the enum. */
static inline const char *
pirr_item_name(pirr_item_kind_t kind) {
    switch (kind) {
    case PIRR_ITEM_BERRY:  return "berries";
    case PIRR_ITEM_BRANCH: return "branch";
    case PIRR_ITEM_STONE:  return "stone";
    default:               return "unknown";
    }
}

/* pirr_item_make returns the item template of a kind (mass, nutrition);
 * the kind field is set. */
pirr_item_t pirr_item_make(uint8_t kind);

/* pirr_tile_yield lists the items pickable on world tile (x, y): a pure
 * function of the seed and the tile, 0 outside the window, on a harvested
 * tile (PIRR_TILE_FLAG_HARVESTED) or with nothing pickable (forest yields
 * branches through `cut`, not `take`). Fills out up to cap, returns the
 * count. */
int pirr_tile_yield(const pirr_world_t *w, int x, int y,
                    pirr_item_t *out, int cap);

/* pirr_tile_fell lists the branch items felled by `cut` on a forest tile.
 * Fills out up to cap, returns the count; 0 if not a forest tile. */
int pirr_tile_fell(const pirr_world_t *w, int x, int y,
                   pirr_item_t *out, int cap);

#endif /* PIRR_ITEM_H */
