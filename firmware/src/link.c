#include "link.h"

#include <stdarg.h>
#include <stdio.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include "pico/stdio_usb.h"
#include "pico/stdio/driver.h"
#include "pico/time.h"
#include "proto.h"

#define TX_QUEUE_LEN 32u

typedef struct {
    uint8_t len;
    uint8_t data[PROTO_MAX_ENCODED];
} tx_item_t;

static StaticQueue_t s_txq_ctrl;
static uint8_t s_txq_storage[TX_QUEUE_LEN * sizeof(tx_item_t)];
static QueueHandle_t s_txq;

static proto_rx_t s_rx;
static volatile link_stats_t s_stats;
volatile uint32_t hb_usb;

void link_init(void)
{
    s_txq = xQueueCreateStatic(TX_QUEUE_LEN, sizeof(tx_item_t), s_txq_storage, &s_txq_ctrl);
}

bool link_send(uint8_t type, const void *payload, size_t len)
{
    tx_item_t item;
    item.len = (uint8_t)proto_encode(type, payload, len, item.data, sizeof(item.data));
    if (item.len == 0 || xQueueSend(s_txq, &item, 0) != pdPASS) {
        taskENTER_CRITICAL();
        s_stats.tx_dropped++;
        taskEXIT_CRITICAL();
        return false;
    }
    return true;
}

void link_log(const char *fmt, ...)
{
    char text[PROTO_MAX_PAYLOAD + 1];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n > PROTO_MAX_PAYLOAD) n = PROTO_MAX_PAYLOAD;
    link_send(MSG_LOG, text, (size_t)n);
}

static void write_raw(const uint8_t *buf, size_t len)
{

    stdio_usb.out_chars((const char *)buf, (int)len);
    hb_usb++;
}

void link_write_now(uint8_t type, const void *payload, size_t len)
{
    uint8_t buf[PROTO_MAX_ENCODED];
    size_t n = proto_encode(type, payload, len, buf, sizeof(buf));
    if (n) write_raw(buf, n);
}

link_stats_t link_get_stats(void)
{
    link_stats_t s;
    taskENTER_CRITICAL();
    s.rx_ok = s_stats.rx_ok;
    s.rx_bad_crc = s_stats.rx_bad_crc;
    s.rx_bad_frame = s_stats.rx_bad_frame;
    s.tx_dropped = s_stats.tx_dropped;
    taskEXIT_CRITICAL();
    return s;
}

static void poll_rx(void)
{
    char buf[64];
    int n;
    while ((n = stdio_usb.in_chars(buf, sizeof(buf))) > 0) {
        uint64_t rx_us = time_us_64();
        for (int i = 0; i < n; i++) {
            uint8_t type;
            const uint8_t *payload;
            size_t len;
            switch (proto_rx_byte(&s_rx, (uint8_t)buf[i], &type, &payload, &len)) {
            case PROTO_RX_FRAME:
                s_stats.rx_ok++;
                app_on_frame(type, payload, len, rx_us);
                break;
            case PROTO_RX_BAD_CRC:   s_stats.rx_bad_crc++;   break;
            case PROTO_RX_BAD_FRAME: s_stats.rx_bad_frame++; break;
            case PROTO_RX_NONE:      break;
            }
        }
    }
}

void link_task(void *arg)
{
    (void)arg;
    bool was_connected = false;
    for (;;) {
        bool connected = stdio_usb_connected();
        if (connected && !was_connected) {

            s_rx.len = 0;
            s_rx.overflow = false;
        }
        was_connected = connected;

        if (connected) {
            poll_rx();

            tx_item_t item;
            while (xQueueReceive(s_txq, &item, 0) == pdPASS) write_raw(item.data, item.len);
        }
        hb_usb++;
        vTaskDelay(1);
    }
}
