#include "ringbuf.h"

static bb_record_t s_ring[RING_RECORDS];
static volatile uint32_t s_head;

void ring_push(const bb_record_t *r)
{
    s_ring[s_head % RING_RECORDS] = *r;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    s_head = s_head + 1u;
}

uint32_t ring_head(void)
{
    uint32_t h = s_head;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return h;
}

const bb_record_t *ring_at(uint32_t k)
{
    return &s_ring[k % RING_RECORDS];
}
