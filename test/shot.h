#ifndef PIRR_TEST_SHOT_H
#define PIRR_TEST_SHOT_H

#include <stdio.h>

#include "replay.h"

/* Debug shot of radius r around the player at the current pos: binary PPM
 * P6, (2r+1)*PIRR_SHOT_SCALE pixels square. Deterministic palette per tile
 * kind; the player is red, MARKED tiles get a white corner pixel. Tile
 * probes do not change the state hash. Test-only helper (shot.c lives in
 * test/, its only consumer is test_replay). */
#define PIRR_SHOT_SCALE 8
void pirr_replay_shot(const pirr_replay_t *rp, int r, FILE *out);

#endif /* PIRR_TEST_SHOT_H */
