#ifndef PIRR_IO_UTIL_H
#define PIRR_IO_UTIL_H

/* Internal: little-endian field IO for the save/load sections of world.c
 * and sim.c, on top of rlk serialize.h -- save files stay portable across
 * machines. Write helpers return 0 on I/O failure, read helpers on
 * truncation. Not part of the public API: do not include from outside
 * src/core. */

#include <stdio.h>

#include "rlk.h"

/* One instantiation per (name, C type, byte size, rlk put/get function). */
#define PIRR_IO_WRITE(name, type, size, put)                               \
    static inline int                                                      \
    name(FILE *f, type v) {                                                \
        uint8_t b[size];                                                   \
        uint8_t *p = b;                                                    \
        put(&p, v);                                                        \
        return fwrite(b, 1, sizeof b, f) == sizeof b;                      \
    }
#define PIRR_IO_READ(name, type, size, get)                                \
    static inline int                                                      \
    name(FILE *f, type *out) {                                             \
        uint8_t b[size];                                                   \
        if (fread(b, 1, sizeof b, f) != sizeof b)                          \
            return 0;                                                      \
        const uint8_t *p = b;                                              \
        *out = get(&p);                                                    \
        return 1;                                                          \
    }

PIRR_IO_WRITE(pirr_write_u8,    uint8_t,  1, rlk_serialize_put_u8)
PIRR_IO_WRITE(pirr_write_u16,   uint16_t, 2, rlk_serialize_put_u16)
PIRR_IO_WRITE(pirr_write_u32,   uint32_t, 4, rlk_serialize_put_u32)
PIRR_IO_WRITE(pirr_write_u64,   uint64_t, 8, rlk_serialize_put_u64)
PIRR_IO_WRITE(pirr_write_i32,   int32_t,  4, rlk_serialize_put_i32)
PIRR_IO_WRITE(pirr_write_float, float,    4, rlk_serialize_put_float)
PIRR_IO_READ(pirr_read_u8,    uint8_t,  1, rlk_serialize_get_u8)
PIRR_IO_READ(pirr_read_u16,   uint16_t, 2, rlk_serialize_get_u16)
PIRR_IO_READ(pirr_read_u32,   uint32_t, 4, rlk_serialize_get_u32)
PIRR_IO_READ(pirr_read_u64,   uint64_t, 8, rlk_serialize_get_u64)
PIRR_IO_READ(pirr_read_i32,   int32_t,  4, rlk_serialize_get_i32)
PIRR_IO_READ(pirr_read_float, float,    4, rlk_serialize_get_float)

#undef PIRR_IO_WRITE
#undef PIRR_IO_READ

#endif /* PIRR_IO_UTIL_H */
