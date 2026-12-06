#ifndef PIRR_REPLAY_H
#define PIRR_REPLAY_H

/* pirr-replay - step-by-step replay engine over a pirr action log.
 *
 * A seed plus an action log defines every intermediate state:
 * state at step K = f(seed, log[0..K]). The engine applies actions one at
 * a time and keeps a serialized snapshot every PIRR_REPLAY_CHECKPOINT
 * steps, so seeking to any K replays only from the nearest snapshot below
 * K. Invariant: the state at K never depends on the path taken to reach it
 * -- pirr_replay_hash_at(k) always equals the hash of a direct replay to
 * k (checked by `pirr-cli verify` and test_replay).
 *
 * Depends on libpirr-core (and rlk through it) only. */

#include <stdio.h>
#include <stdint.h>

#include "pirr.h"

#define PIRR_REPLAY_CHECKPOINT 64

typedef struct {
    FILE *f;      /* serialized sim state (anonymous tmpfile) */
    long step;    /* replay step this snapshot was taken at */
} pirr_replay_snap_t;

typedef struct {
    pirr_sim_t sim;
    pirr_world_buffers_t wbuf;
    const pirr_action_t *acts;  /* borrowed log actions, not copied */
    long n;                     /* action count */
    uint64_t seed;
    long pos;                   /* state is at step pos (actions applied) */
    pirr_replay_snap_t *snaps;
    long n_snaps;
    long cap_snaps;
} pirr_replay_t;

/* Init the replay on an already-loaded log (actions borrowed). Takes the
 * step-0 snapshot. Returns 0, or -1 on snapshot failure. */
int pirr_replay_open(pirr_replay_t *j, const pirr_action_log_t *log,
                      uint64_t seed);

/* Close the snapshot files and free the snapshot table. */
void pirr_replay_close(pirr_replay_t *j);

/* Apply the next action, if any. Returns the new pos. */
long pirr_replay_step(pirr_replay_t *j);

/* Seek to step k (0..n): the replay state becomes exactly f(seed,
 * log[0..k]). Returns 0, or -1 when k is out of range. */
int pirr_replay_seek(pirr_replay_t *j, long k);

/* Hash of the state at the current pos. */
uint64_t pirr_replay_hash(const pirr_replay_t *j);

/* Seek to k and return the hash there (the replay is left at step k).
 * Returns 0 on an out-of-range k. */
uint64_t pirr_replay_hash_at(pirr_replay_t *j, long k);

/* Debug shot of radius r around the player at the current pos: binary PPM
 * P6, (2r+1)*PIRR_SHOT_SCALE pixels square. Deterministic palette per tile
 * type (this is a debug render, not the game renderer); the player is
 * red, other entities yellow, MARKED tiles get a white corner pixel, so
 * player diffs are visible on the generated background. Tile probes do not
 * change the state hash. */
#define PIRR_SHOT_SCALE 8
void pirr_replay_shot(pirr_replay_t *j, int r, FILE *out);

/* State inspection at the current pos (call pirr_replay_seek first).
 * Byte-stable, versioned output on out. */

/* One-line-per-field dump: seed, step, hash, clock, player position and
 * tile, needs, wound, inventory, death. */
void pirr_replay_dump(pirr_replay_t *j, FILE *out);

/* ASCII map of radius r (tiles) around the player: one char per tile,
 * '@' on the player. Chars: water ~, sand :, grass ., forest T, rock #.
 * Probes tiles outside the window without moving it or changing the
 * state hash. */
void pirr_replay_map(pirr_replay_t *j, int r, FILE *out);

/* Stop conditions over the state at the current pos. */
typedef enum {
    PIRR_COND_DEAD = 0,   /* player is dead */
    PIRR_COND_NEED_LT,    /* needs.v[need] < thresh */
    PIRR_COND_TILE_EQ,    /* player stands on tile type tile */
    PIRR_COND_HASH_NE,    /* state hash != hash */
    PIRR_COND_COUNT
} pirr_cond_kind_t;

typedef struct {
    int kind;       /* pirr_cond_kind_t */
    int need;       /* PIRR_COND_NEED_LT: pirr_need index */
    float thresh;   /* PIRR_COND_NEED_LT */
    uint8_t tile;   /* PIRR_COND_TILE_EQ */
    uint64_t hash;  /* PIRR_COND_HASH_NE */
} pirr_cond_t;

/* 1 when cond holds on the state at the current pos. */
int pirr_cond_holds(pirr_replay_t *j, const pirr_cond_t *c);

/* First step in [0..n] where cond holds, by binary search over seeks
 * (assumes cond is false on a prefix, true on the suffix -- true for
 * death, monotone need drops, ...). Returns -1 when never true. The
 * replay is left at the returned step (or at n). */
long pirr_replay_first(pirr_replay_t *j, const pirr_cond_t *c);

/* Byte-stable run reports, shared by pirr-cli and fuzz_pirr. */

/* Tile spacing between surveyed windows of the CSV report. */
#define PIRR_SURVEY_STRIDE 512

/* Everything the report writers need from one replayed run. */
typedef struct {
    pirr_sim_t *sim;          /* non-const: the csv writer re-syncs windows */
    uint64_t seed;
    long steps;
    uint64_t hash;
    const uint64_t *cp_hash;  /* checkpoints */
    const long *cp_step;
    int n_cp;
    int invariant_ok, clock_ok, needs_ok;
    int cred_ok, in_largest;
    pirr_metrics_t *met;          /* non-const: the csv writer recomputes */
    pirr_metrics_scratch_t *scr; /* csv writer scratch */
} pirr_report_t;

/* Full run report as "pirr-report v5" JSON on o: hash, checkpoints,
 * invariants, credibility, window metrics. Returns 0. */
int pirr_replay_report_json(const pirr_report_t *rep, FILE *o);

/* Per-window worldgen metrics as CSV on c: one line per surveyed window,
 * a side x side grid around the spawn, PIRR_SURVEY_STRIDE tiles apart.
 * Re-syncs the world window on each probe, then restores the replay-end
 * state (window on the player, *met and in_largest recomputed). */
int pirr_replay_report_csv(pirr_report_t *rep, FILE *c, int windows);

#endif /* PIRR_REPLAY_H */
