#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "replay.h"

/* Serialize the current sim into a fresh anonymous tmpfile and append it
 * to the snapshot table. Snapshot failure is not fatal: seeks then fall
 * back to an older snapshot (or to a full replay from step 0). */
static int
snapshot(pirr_replay_t *j) {
    if (!j->keep_snaps)
        return 0;
    if (j->n_snaps == j->cap_snaps) {
        const long ncap = j->cap_snaps ? j->cap_snaps * 2 : 8;
        pirr_replay_snap_t *ns = realloc(j->snaps,
                                          (size_t)ncap * sizeof *ns);
        if (!ns)
            return -1;
        j->snaps = ns;
        j->cap_snaps = ncap;
    }
    FILE *f = tmpfile();
    if (!f)
        return -1;
    if (pirr_sim_save(&j->sim, f) != RLK_OK) {
        fclose(f);
        return -1;
    }
    j->snaps[j->n_snaps].f = f;
    j->snaps[j->n_snaps].step = j->pos;
    j->n_snaps++;
    return 0;
}

int
pirr_replay_open_ex(pirr_replay_t *j, const pirr_action_log_t *log,
                    uint64_t seed, int keep_snaps) {
    assert(j && log && log->actions);
    memset(j, 0, sizeof *j);
    j->acts = log->actions;
    j->n = (long)log->n;
    j->seed = seed;
    j->pos = 0;
    j->keep_snaps = keep_snaps;
    pirr_sim_init(&j->sim, seed, &j->wbuf);
    return snapshot(j);
}

int
pirr_replay_open(pirr_replay_t *j, const pirr_action_log_t *log,
                  uint64_t seed) {
    return pirr_replay_open_ex(j, log, seed, 1);
}

void
pirr_replay_close(pirr_replay_t *j) {
    assert(j);
    for (long i = 0; i < j->n_snaps; i++)
        fclose(j->snaps[i].f);
    free(j->snaps);
    j->snaps = NULL;
    j->n_snaps = 0;
    j->cap_snaps = 0;
}

long
pirr_replay_step(pirr_replay_t *j) {
    assert(j);
    if (j->pos < j->n) {
        pirr_sim_apply(&j->sim, j->acts[j->pos]);
        j->pos++;
        if (j->pos % PIRR_REPLAY_CHECKPOINT == 0)
            (void)snapshot(j);
    }
    return j->pos;
}

/* Restore the newest snapshot at or below step k. Returns the restored
 * step, or -1 when no snapshot covers k. */
static long
restore(pirr_replay_t *j, long k) {
    for (long i = j->n_snaps - 1; i >= 0; i--) {
        if (j->snaps[i].step > k)
            continue;
        FILE *f = j->snaps[i].f;
        rewind(f);
        if (pirr_sim_load(&j->sim, f) != RLK_OK)
            return -1;
        j->pos = j->snaps[i].step;
        return j->pos;
    }
    return -1;
}

int
pirr_replay_seek(pirr_replay_t *j, long k) {
    assert(j);
    if (k < 0 || k > j->n)
        return -1;
    if (k < j->pos && restore(j, k) < 0) {
        /* No snapshot below k: restart from scratch. */
        pirr_sim_init(&j->sim, j->seed, &j->wbuf);
        j->pos = 0;
    }
    while (j->pos < k)
        pirr_replay_step(j);
    /* Re-sync the world window on the player for inspection; last_visit is
     * not part of the state hash, so this cannot change the hash. */
    const pirr_entity_t *pl = &j->sim.ents.ents[PIRR_PLAYER_ID];
    pirr_world_sync(&j->sim.world, pl->base.x, pl->base.y, j->sim.turn);
    return 0;
}

uint64_t
pirr_replay_hash(const pirr_replay_t *j) {
    assert(j);
    return pirr_sim_hash(&j->sim);
}
