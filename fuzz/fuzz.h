#ifndef PIRR_FUZZ_H
#define PIRR_FUZZ_H

/* Fuzz engine shared by the fuzz_pirr binary and test_fuzz. */

#include <stdint.h>
#include <stdio.h>

#include "pirr.h"
#include "replay.h"

#define PIRR_FUZZ_DEFAULT_N     1000L  /* robustness seeds 1..N */
#define PIRR_FUZZ_DEFAULT_STEPS 256L   /* actions per robustness seed */
#define PIRR_FUZZ_DEFAULT_M     64L    /* credibility seeds 1..M */
#define PIRR_FUZZ_WINDOWS       9      /* surveyed windows per seed (3x3) */

/* Deterministic robustness policy: Park-Miller LCG, walk in 8 directions
 * (10% wait, 2% rest, 1% sleep, 5% place, 1% clean). Byte-identical to the
 * original awk gen_log driver. Fills log->actions (caller buffer) and sets
 * log->n/have_seed/seed. Returns 0, -1 when steps > cap. */
int pirr_fuzz_gen_policy(uint64_t seed, long steps, pirr_action_log_t *log);

/* The policy log of seed as a v9 action log on out (repro helper:
 * `fuzz/fuzz_pirr log SEED [STEPS]`). */
int pirr_fuzz_print_policy_log(uint64_t seed, long steps, FILE *out);

/* Per-seed outcome of one run. */
typedef struct {
    uint64_t hash;
    long water;      /* water tiles in the final loaded window */
    int entities_ok; /* entities inside the window + per-step cost <= nominal */
    int clock_ok;    /* sum of effective costs == clock advance */
    int needs_ok;    /* needs in [0,1] */
} pirr_fuzz_run_t;

/* Replay n actions on *sim (already init'd), checking the invariants at
 * every step; fills out (hash + water over the final window). Returns 0. */
int pirr_fuzz_run(pirr_sim_t *sim, const pirr_action_t *acts, size_t n,
                  pirr_fuzz_run_t *out);

/* stdin mode (AFL/zzuf): replay the v9 action log read from in. The seed
 * is --seed when given, else the log's "# seed" comment, else the FNV-1a
 * hash of the raw input. When dump_dir is non-NULL, the raw input is saved
 * as <dump_dir>/in-<fnv1a>.log before the replay (the crash repro). Prints
 * the final hash line on out. Returns 0 ok, 2 usage/IO, 3 log parse error. */
int pirr_fuzz_stdin(FILE *in, uint64_t seed_arg, const char *dump_dir,
                    FILE *out);

/* Batch modes: emit the JSON report on out, byte-identical to the tracked
 * oracles fuzz/golden/robustness.json and fuzz/golden/credibility.json.
 * Return 0 ok, 1 when the report records crashes (robustness) or hard
 * violations (credibility), 2 usage. Credibility: with_runs=1 emits the
 * exploratory v5 report with per-seed runs[]; with_runs=0 emits the tracked
 * v6 report (quantiles + hard_violations only). */
int pirr_fuzz_robustness(long n, long steps, FILE *out);
int pirr_fuzz_credibility(long n, int with_runs, FILE *out);

/* Oracle gate: byte-compare the fresh report rep (rewound before and
 * after) against the tracked report file ref; silently skipped when ref
 * is NULL, unreadable, or recorded with another seed count ("seeds" != n).
 * Returns 1 on any diff (message on stderr), 0 otherwise. */
int pirr_fuzz_check_ref(FILE *rep, const char *ref, long n);

#endif /* PIRR_FUZZ_H */
