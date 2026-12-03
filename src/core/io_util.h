#ifndef PIRR_IO_UTIL_H
#define PIRR_IO_UTIL_H

/* Internal: little-endian field IO for the save/load sections of world.c
 * and sim.c, on top of rlk serialize.h -- save files stay portable across
 * machines. Write helpers return 0 on I/O failure, read helpers on
 * truncation. Not part of the public API: do not include from outside
 * src/core. */

#include <stdio.h>

#include "rlk.h"

static inline int
pirr_write_u8(FILE *f, uint8_t v) {
    uint8_t b[1];
    uint8_t *p = b;
    rlk_serialize_put_u8(&p, v);
    return fwrite(b, 1, sizeof b, f) == sizeof b;
}

static inline int
pirr_write_u16(FILE *f, uint16_t v) {
    uint8_t b[2];
    uint8_t *p = b;
    rlk_serialize_put_u16(&p, v);
    return fwrite(b, 1, sizeof b, f) == sizeof b;
}

static inline int
pirr_write_u32(FILE *f, uint32_t v) {
    uint8_t b[4];
    uint8_t *p = b;
    rlk_serialize_put_u32(&p, v);
    return fwrite(b, 1, sizeof b, f) == sizeof b;
}

static inline int
pirr_write_u64(FILE *f, uint64_t v) {
    uint8_t b[8];
    uint8_t *p = b;
    rlk_serialize_put_u64(&p, v);
    return fwrite(b, 1, sizeof b, f) == sizeof b;
}

static inline int
pirr_write_i32(FILE *f, int32_t v) {
    uint8_t b[4];
    uint8_t *p = b;
    rlk_serialize_put_i32(&p, v);
    return fwrite(b, 1, sizeof b, f) == sizeof b;
}

static inline int
pirr_write_float(FILE *f, float v) {
    uint8_t b[4];
    uint8_t *p = b;
    rlk_serialize_put_float(&p, v);
    return fwrite(b, 1, sizeof b, f) == sizeof b;
}

static inline int
pirr_read_u8(FILE *f, uint8_t *out) {
    uint8_t b[1];
    if (fread(b, 1, sizeof b, f) != sizeof b)
        return 0;
    const uint8_t *p = b;
    *out = rlk_serialize_get_u8(&p);
    return 1;
}

static inline int
pirr_read_u16(FILE *f, uint16_t *out) {
    uint8_t b[2];
    if (fread(b, 1, sizeof b, f) != sizeof b)
        return 0;
    const uint8_t *p = b;
    *out = rlk_serialize_get_u16(&p);
    return 1;
}

static inline int
pirr_read_u32(FILE *f, uint32_t *out) {
    uint8_t b[4];
    if (fread(b, 1, sizeof b, f) != sizeof b)
        return 0;
    const uint8_t *p = b;
    *out = rlk_serialize_get_u32(&p);
    return 1;
}

static inline int
pirr_read_u64(FILE *f, uint64_t *out) {
    uint8_t b[8];
    if (fread(b, 1, sizeof b, f) != sizeof b)
        return 0;
    const uint8_t *p = b;
    *out = rlk_serialize_get_u64(&p);
    return 1;
}

static inline int
pirr_read_i32(FILE *f, int32_t *out) {
    uint8_t b[4];
    if (fread(b, 1, sizeof b, f) != sizeof b)
        return 0;
    const uint8_t *p = b;
    *out = rlk_serialize_get_i32(&p);
    return 1;
}

static inline int
pirr_read_float(FILE *f, float *out) {
    uint8_t b[4];
    if (fread(b, 1, sizeof b, f) != sizeof b)
        return 0;
    const uint8_t *p = b;
    *out = rlk_serialize_get_float(&p);
    return 1;
}

#endif /* PIRR_IO_UTIL_H */
