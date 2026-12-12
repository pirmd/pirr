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
#define PIRR_FUZZ_SURVEY_STRIDE 512    /* spacing between surveyed windows */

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
    long water;       /* water tiles in the spawn window (window at init) */
    int entities_ok;  /* entities inside the loaded window */
    int cost_ok;      /* per-step clock advance <= nominal action cost */
    int clock_ok;     /* sum of effective costs == clock advance */
    int needs_ok;     /* needs in [0,1] */
    int needs_mono_ok; /* needs only decrease (allowlist: warmth relaxes,
                          drink/eat/rest/sleep restore their need) */
    int save_ok;      /* save -> load -> hash round-trip preserved the hash */
} pirr_fuzz_run_t;

/* Replay n actions on *sim (already init'd), checking the invariants at
 * every step; fills out (hash when want_hash, + water counted on the spawn
 * window before any action moves it). save_ok is set to 1 here; the
 * robustness batch overwrites it with the round-trip result. Returns 0. */
int pirr_fuzz_run(pirr_sim_t *sim, const pirr_action_t *acts, size_t n,
                  pirr_fuzz_run_t *out, int want_hash);

/* stdin mode (AFL/zzuf): replay the v9 action log read from in. The seed
 * is --seed when given, else the log's "# seed" comment, else the FNV-1a
 * hash of the raw input. When dump_dir is non-NULL, the raw input is saved
 * as <dump_dir>/in-<fnv1a>.log before the replay (the crash repro). Prints
 * the final hash line on out. Returns 0 ok, 2 usage/IO, 3 log parse error,
 * 4 invariant violated (AFL_CRASH_EXITCODE=4). */
int pirr_fuzz_stdin(FILE *in, uint64_t seed_arg, const char *dump_dir,
                    FILE *out);

/* stdin-raw mode (AFL/zzuf on the sim alone, no log parser): read raw
 * little-endian u32 words from in -- word 0 is the seed, every later
 * word is one action (kind = 1 + word % (PIRR_ACT_COUNT - 1), so every
 * word decodes to a playable kind; MOVE takes bytes 1-2 as signed dx/dy, EAT
 * byte 1 as the inventory index; a trailing partial word, seed word
 * included, is zero-padded, the action stream ends with the input, and
 * inputs longer than the action cap replay their head). When dump_dir is
 * non-NULL the raw input is saved as <dump_dir>/in-<fnv1a>.bin before
 * the replay. Prints the final hash line on out. Returns 0 ok, 2 IO,
 * 4 invariant violated (AFL_CRASH_EXITCODE=4). */
int pirr_fuzz_stdin_raw(FILE *in, const char *dump_dir, FILE *out);

/* save-stdin mode (AFL/zzuf on the deserializer): read a raw pirr save
 * (pirr_sim_save format) from in, load it with pirr_sim_load (the seed is
 * peeked from the save header so mutations of it stay consistent), check
 * the state invariants and print the hash line on out. Returns 0 ok,
 * 2 IO, 3 load error, 4 invariant violated. */
int pirr_fuzz_save_stdin(FILE *in, FILE *out);

/* Batch modes: emit the JSON report on out, byte-identical to the tracked
 * oracles fuzz/golden/robustness.json and fuzz/golden/credibility.json.
 * Robustness sweeps seeds 1..N (the edge seeds 0 and UINT64_MAX are
 * covered by test_fuzz).
 * Return 0 ok, 1 when the report records crashes (robustness) or hard
 * violations (credibility), 2 usage. Credibility: with_runs=1 emits the
 * exploratory v7 report with the full per-seed pirr-report v5 in runs[];
 * with_runs=0 emits the tracked v6 report (quantiles + hard_violations
 * only). */
int pirr_fuzz_robustness(long n, long steps, FILE *out);
int pirr_fuzz_credibility(long n, int with_runs, FILE *out);

/* Oracle gate: byte-compare the fresh report rep (rewound before and
 * after) against the tracked report file ref; skipped when ref is NULL or
 * recorded with another seed count ("seeds" != n), with a stderr warning
 * when ref is given but unreadable. Returns 1 on any diff (message on
 * stderr), 0 otherwise. */
int pirr_fuzz_check_ref(FILE *rep, const char *ref, long n);

#endif /* PIRR_FUZZ_H */
