#ifndef PIRR_IO_UTIL_H
#define PIRR_IO_UTIL_H

/* Internal: whole-buffer-or-fail IO helpers shared by the save/load
 * sections of world.c and sim.c (native-endian, same-machine format).
 * Not part of the public API: do not include from outside src/core. */

#include <stdio.h>

static inline int
pirr_write_all(FILE *f, const void *p, size_t n) {
    return fwrite(p, 1, n, f) == n;
}

static inline int
pirr_read_all(FILE *f, void *p, size_t n) {
    return fread(p, 1, n, f) == n;
}

#endif /* PIRR_IO_UTIL_H */
