# World generation

The worldgen knobs, in game terms. Units and contracts live with the
defines (src/core/world.h tuning block, src/core/world.c
pirr_world_init); update this file in the same commit as any change.
A knob change is a mechanics change: re-record the oracles with it
(doc/devel.md, "Oracles"). Every knob reshapes the world for all
seeds at once: a seed fixes a map, the knobs fix the kind of maps.

## Terrain shape

Three fractal noise fields (fBm) drive everything: altitude,
humidity, temperature noise. In each field: freq sets the size of
the shapes (lower = vaster expanses, higher = broken patches),
octaves the detail layered on top, gain the weight of each octave,
salt a decorrelator so the fields differ on the same seed.

- altitude: freq 0.08, 4 octaves, salt 11 -- the relief
- humidity: freq 0.11, 4 octaves, salt 23 -- slightly finer than the
  relief, and locally jittered by the temperature noise (amp 0.03),
  which mottles the forest line
- temperature noise: freq 0.25, 2 octaves, salt 37 -- small and local

## Altitude, water, biomes

The altitude field is in [0,1), read in meters through
PIRR_ALT_SCALE_M (1200 m). The tile kind is a ladder on it: below
PIRR_SEA_LEVEL (0.40) water, up to PIRR_BEACH_LEVEL (0.45) sand,
above PIRR_ROCK_LEVEL (0.80) bare rock; in between, grass, or forest
where humidity exceeds PIRR_FOREST_HUM (0.55). Where boxes overlap
the largest margin wins, so thresholds can be moved one by one.

Each tile also gets derived values: fertility = humidity scaled down
by altitude (lowlands are the fertile ground), vegetation cover =
humidity, and 3 visual variants drawn from the position hash.

## Climate

Temperature is an annual mean per tile: 18 deg C at the world
origin, cooling about 22 deg C every 512 tiles along Y, plus or
minus 2 deg C of local noise. It is a pure function of (seed, wy):
no window or chunk size can shift it.

## Start position

pirr_world_spawn scans a 256x256 rect around the world origin,
row-major, for the first tile that is enterable land (altitude in
the sand-grass-forest band), flat (step to each cardinal neighbour
at most 0.03 in field units), and with water within a Chebyshev
radius of 4 tiles. No match: the sim falls back to the world origin.
