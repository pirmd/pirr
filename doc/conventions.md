# Conventions

Project-specific decisions only.

- Palette: 22 base colors in src/app/palette.h, the single source of hue.
  Sprite, shadow and HUD pixels use exact palette entries; terrain tiles
  are deterministic brightness-shaded derivatives of a base entry; text is
  anti-aliased. See the header comment of palette.h for the exact rule.
- External devel/ libs (rlk, pxl) are consumed from their checkout with a
  flat `-I$(LIB_DIR)`. Consumers include only the umbrella headers:
  `rlk.h` for rlk, `pxl.h` for pxl — never a bare lib header name. rlk and
  pxl both provide err.h and geom.h, so a quoted include would resolve to
  the first -I on the path and collide silently. Namespaced
  `#include <pxl/x.h>` / `<rlk/x.h>` arrives with the Pitchfork (PFL)
  migration of the libs themselves (public headers under `include/<lib>/`,
  tracked in the libs' TODO); no symlink intermediate step. pirr's own
  headers stay granular inside src/core, but every consumer — app modules
  included — goes through the `pirr.h` umbrella, never a bare core header
  name: rlk now ships world.h too, and a quoted `#include "world.h"` from
  src/app would resolve to rlk's copy via -I order and collide silently.
