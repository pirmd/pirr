/* AFL/zzuf target: one v9 action log on stdin (seed line included,
 * required); a parse error is rc 3, the replay runs on the replay
 * engine with per-step invariants. */

#include <stdio.h>
#include <stdlib.h>

#include "fuzz.h"

int
main(void) {
    return pirr_fuzz_stdin(stdin, getenv("PIRR_FUZZ_DUMP"), stdout);
}
