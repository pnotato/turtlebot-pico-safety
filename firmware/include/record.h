#ifndef RECORD_H
#define RECORD_H

#include <stdint.h>
#include "crc16.h"

#define REC_FLAG_FRESH      (1u << 0)
#define REC_FLAG_NO_DATA    (1u << 1)
#define REC_FLAG_DTC_SHIFT  8u

typedef struct __attribute__((packed)) {
    uint32_t t_us;
    uint16_t seq;
    uint16_t flags;
    int16_t  cmd_v;
    int16_t  cmd_w;
    int32_t  left_ticks;
    int32_t  right_ticks;
    int16_t  gyro_z;
    int16_t  ax, ay, az;
    uint16_t batt_mv;
    uint16_t crc;
} bb_record_t;

_Static_assert(sizeof(bb_record_t) == 32, "record must be 32 bytes");

static inline void record_seal(bb_record_t *r)
{
    r->crc = crc16(r, sizeof(*r) - sizeof(r->crc));
}

static inline int record_ok(const bb_record_t *r)
{
    return r->crc == crc16(r, sizeof(*r) - sizeof(r->crc));
}

#endif
