#ifndef PIRR_REPLAY_H
#define PIRR_REPLAY_H

/* pirr-replay - step-by-step replay of a pirr action log: the state at
 * step K is f(seed, log[0..K)), reached by replaying from step 0. */

#include <stdio.h>
#include <stdint.h>

#include "pirr.h"

/* pirr_replay_t: declare instances static -- the embedded world buffers
 * make this well over 1 MB, and a stack instance overflows the session
 * stack. */
typedef struct {
    uint64_t seed;
    const pirr_action_t *actions;   /* borrowed log actions, not copied */
    long n;                         /* action count */
    long step;                      /* the state reflects log[0..step) */
    pirr_sim_t sim;
    pirr_world_buffers_t wbuf;    /* core keeps world buffers caller-owned */
} pirr_replay_t;

void pirr_replay_init(pirr_replay_t *rp, const pirr_action_log_t *log,
                      uint64_t seed);

long pirr_replay_step(pirr_replay_t *rp);

uint64_t pirr_replay_hash(const pirr_replay_t *rp);

/* pirr_log_load loads the action log (path NULL or "-" = stdin) into
 * log; on failure prints the load error and returns the exit code (3),
 * on success returns 0. */
int pirr_log_load(const char *prog, const char *log_path,
                  pirr_action_log_t *log);

typedef enum {
    PIRR_COND_DEAD = 0,   /* player is dead */
    PIRR_COND_NEED_LT,    /* needs.v[need] < thresh */
    PIRR_COND_TILE_EQ,    /* player stands on tile_kind */
    PIRR_COND_COUNT
} pirr_cond_kind_t;

typedef struct {
    pirr_cond_kind_t kind;
    int need;                     /* PIRR_COND_NEED_LT: pirr_need index */
    float thresh;                 /* PIRR_COND_NEED_LT */
    pirr_tile_kind_t tile_kind;  /* PIRR_COND_TILE_EQ */
} pirr_cond_t;

/* pirr_replay_first returns the first step in [0..n] where cond holds,
 * scanning from step 0 (the replay restarts). Returns -1 when never
 * true; the replay is left at the returned step (or at n). */
long pirr_replay_first(pirr_replay_t *rp, const pirr_cond_t *c);

/* pirr_replay_dump writes the per-field state view at the current pos to
 * out; byte-stable, so two code states can be diffed at the same step. */
void pirr_replay_dump(const pirr_replay_t *rp, FILE *out);

/* pirr_replay_map writes an ASCII map of radius r (tiles) around the
 * player to out: water ~, sand :, grass ., forest T, rock #. Probes
 * outside the loaded window without changing the state hash. */
void pirr_replay_map(const pirr_replay_t *rp, int r, FILE *out);

/* pirr_report_t: everything the report writer needs from one run; the
 * byte-stable output is shared by pirr-cli and fuzz_credibility --runs. */
typedef struct {
    const pirr_sim_t *sim;
    uint64_t seed;
    long steps;
    uint64_t hash;
    const uint64_t *cp_hash;
    const long *cp_step;
    int n_cp;
    int invariant_ok;
    int clock_ok;
    int needs_ok;
    int needs_mono_ok;
    int cred_ok;
    int in_largest;
    const pirr_metrics_t *met;
} pirr_report_t;

/* pirr_replay_report_json writes rep as "pirr-report v5" JSON on out. */
void pirr_replay_report_json(const pirr_report_t *rep, FILE *out);

#endif /* PIRR_REPLAY_H */
