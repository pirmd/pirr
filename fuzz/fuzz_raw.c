/* AFL/zzuf target: raw little-endian u32 words on stdin -- word 0 is
 * the seed, every later word one action (layout: fuzz.h). No parser on
 * the path, every input decodes; invariants are checked per step. */

#include <stdio.h>
#include <stdlib.h>

#include "fuzz.h"

int
main(void) {
    return pirr_fuzz_stdin_raw(stdin, getenv("PIRR_FUZZ_DUMP"), stdout);
}
