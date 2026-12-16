#ifndef CRC16_H
#define CRC16_H

#include <stddef.h>
#include <stdint.h>

#define CRC16_INIT 0xFFFFu

uint16_t crc16_update(uint16_t crc, const void *data, size_t len);

static inline uint16_t crc16(const void *data, size_t len)
{
    return crc16_update(CRC16_INIT, data, len);
}

#endif
