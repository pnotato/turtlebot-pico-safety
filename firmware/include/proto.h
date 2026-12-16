#ifndef PROTO_H
#define PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PROTO_MAX_PAYLOAD   120u
#define PROTO_MAX_RAW       (1u + PROTO_MAX_PAYLOAD + 2u)
#define PROTO_MAX_ENCODED   (PROTO_MAX_RAW + PROTO_MAX_RAW / 254u + 2u)

enum {
    MSG_STATE        = 0x01,
    MSG_RESET_DTCS   = 0x02,
    MSG_LIST_SLOTS   = 0x03,
    MSG_DUMP_SLOT    = 0x04,
    MSG_ERASE_SLOTS  = 0x05,
};

enum {
    MSG_STOP         = 0x81,
    MSG_DTC          = 0x82,
    MSG_STATUS       = 0x83,
    MSG_DUMP_DATA    = 0x84,
    MSG_DUMP_END     = 0x85,
    MSG_LOG          = 0x86,
    MSG_SLOT_INFO    = 0x87,
};

typedef struct __attribute__((packed)) {
    uint16_t seq;
    uint32_t t_ms;
    int16_t  cmd_v, cmd_w;
    int32_t  left, right;
    int16_t  gyro_z;
    int16_t  ax, ay, az;
    uint16_t batt_mv;
} proto_state_t;

typedef struct __attribute__((packed)) {
    uint8_t  code;
    uint8_t  active;
    uint32_t t_ms;
    uint32_t onset_ms;
    uint32_t detect_us;
    uint8_t  mask;
} proto_dtc_t;

#define PROTO_NUM_TASKS 6
typedef struct __attribute__((packed)) {
    uint32_t uptime_ms;
    int16_t  temp_centi_c;
    uint8_t  dtc_mask;
    uint8_t  boot_by_watchdog;
    uint32_t records;
    uint32_t rx_ok;
    uint32_t rx_bad_crc;
    uint32_t rx_bad_frame;
    uint32_t rx_seq_gaps;
    uint32_t tx_dropped;
    uint16_t rec_late_mean_us;
    uint16_t rec_late_max_us;
    uint32_t rec_overruns;
    uint16_t cpu_load_permille;
    uint16_t sensor_irq_task_max_us;
    uint32_t sensor_overruns;
    uint32_t dtc_detect_max_us;
    uint16_t stack_free_words[PROTO_NUM_TASKS];
} proto_status_t;

typedef struct __attribute__((packed)) {
    uint8_t  slot;
    uint8_t  valid;
    uint32_t event_no;
    uint8_t  dtc;
    uint16_t n_records;
    uint16_t pre_records;
    uint32_t fault_t_us;
} proto_slot_info_t;

#define PROTO_DUMP_RECORDS_PER_FRAME 3u

_Static_assert(sizeof(proto_state_t) <= PROTO_MAX_PAYLOAD, "state too big");
_Static_assert(sizeof(proto_status_t) <= PROTO_MAX_PAYLOAD, "status too big");
_Static_assert(3 + PROTO_DUMP_RECORDS_PER_FRAME * 32 <= PROTO_MAX_PAYLOAD, "dump frame too big");

size_t proto_encode(uint8_t type, const void *payload, size_t len, uint8_t *out, size_t out_cap);

typedef struct {
    uint8_t buf[PROTO_MAX_ENCODED];
    size_t  len;
    bool    overflow;
} proto_rx_t;

typedef enum { PROTO_RX_NONE, PROTO_RX_FRAME, PROTO_RX_BAD_CRC, PROTO_RX_BAD_FRAME } proto_rx_result_t;

proto_rx_result_t proto_rx_byte(proto_rx_t *rx, uint8_t byte, uint8_t *type,
                                const uint8_t **payload, size_t *len);

int proto_expected_len(uint8_t type);

#endif
