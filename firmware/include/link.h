#ifndef LINK_H
#define LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t rx_ok;
    uint32_t rx_bad_crc;
    uint32_t rx_bad_frame;
    uint32_t tx_dropped;
} link_stats_t;

void link_init(void);

bool link_send(uint8_t type, const void *payload, size_t len);

void link_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

void link_write_now(uint8_t type, const void *payload, size_t len);

link_stats_t link_get_stats(void);

void link_task(void *arg);

extern volatile uint32_t hb_usb;

void app_on_frame(uint8_t type, const uint8_t *payload, size_t len, uint64_t rx_us);

#endif
