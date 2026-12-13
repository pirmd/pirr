/* AFL/zzuf target: a raw pirr save (pirr_sim_save format) on stdin;
 * a load error is rc 3, the loaded state must pass the invariants. */

#include <stdio.h>

#include "fuzz.h"

int
main(void) {
    return pirr_fuzz_save_stdin(stdin, stdout);
}
