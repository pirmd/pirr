#ifndef PIRR_PARSE_H
#define PIRR_PARSE_H

/* Private header shared by the pirr binaries (app, cli, fuzz), not part
 * of the public API. */

#include <stdlib.h>

/* pirr_parse_long parses s as a long within [lo..hi], any base;
 * returns 0 and sets *out on success, -1 on any mismatch. */
static inline int
pirr_parse_long(const char *s, long lo, long hi, long *out) {
    char *end = NULL;
    const long v = strtol(s, &end, 0);
    if (end == s || *end != '\0' || v < lo || v > hi)
        return -1;
    *out = v;
    return 0;
}

#endif /* PIRR_PARSE_H */
