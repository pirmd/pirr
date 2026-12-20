# Naming conventions

Base C conventions (verbs, counts and sizes, argument order) live in
the rlk repo's docs/conventions.md, which pirr follows; this file
lists only pirr-specific terms.

1. Accessor suffix `_anywhere`: the value is defined at any world
   position, loaded window or not, and the call never returns NULL.
   Without the suffix the accessor is window-bound, NULL outside the
   loaded window (pirr_world_tile vs pirr_world_tile_anywhere).
   Outside the window the value comes from pure worldgen evaluation,
   bit-identical to the in-window value, so rendering is continuous
   across the window edge. The suffix keeps its meaning when no
   window-bound twin exists (pirr_world_alt_anywhere); queries that
   need no window at all join the family (pirr_world_spawn). One
   suffix, one contract, after the POSIX `_r` family.
2. "Window" is the world window: the chunk-aligned square of
   PIRR_WINDOW_NCHUNKS chunks the world keeps in memory
   (pirr_world_t.win_cx, win_valid), the only thing "loaded". The
   graphic window is pxl vocabulary and stays in the app layer
   (canvas, W, H); core code never uses "window" for it. Outside the
   window is the rest of the infinite world, served by field probes
   and on-the-spot tile evaluation (the `_anywhere` family).
3. Enum to string: a static inline switch in the public header naming
   each value, "unknown" as the fallback; no lookup table, no assert.
   pirr_tile_kind_name, pirr_act_kind_name, pirr_need_name,
   pirr_wound_state_name, pirr_death_cause_name, pirr_item_name. The
   parameter takes the enum's typedef type (callers holding a storage
   byte pass it as-is: int to enum is implicit in C, out-of-range still
   lands on "unknown"). Each name() sits next to the enum it names.
4. Discriminant vocabulary: `kind` names every category enum -- pirr's
   own (pirr_act_kind_t, pirr_item_kind_t, pirr_cond_kind_t,
   pirr_tile_kind_t) and rlk's (rlk_tile_t.kind, rlk_wg_field_kind_t,
   bsp split kinds): one word for the concept across the ecosystem,
   "type" staying a word of the C language. The semantic name wins
   when one exists: wound state, death cause, action result.
5. Discriminant storage: a serialized POD carries its discriminant as
   a uint8_t holding the enum's constants, the comment naming the
   enum -- the explicit width is the contract (save byte, load
   validation < COUNT, hash folds values). A typed enum field is for
   non-serialized config only (rlk_wg_field_t). An ordinal level with
   arithmetic (wound severity 0..3) stays a raw integer, not an enum.
