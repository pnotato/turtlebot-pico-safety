#ifndef RINGBUF_H
#define RINGBUF_H

#include <stdint.h>
#include "record.h"

#define RING_RECORDS 6000u

void ring_push(const bb_record_t *r);

uint32_t ring_head(void);

const bb_record_t *ring_at(uint32_t k);

#endif
