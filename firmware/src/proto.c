#include "proto.h"

#include <string.h>
#include "crc16.h"

static size_t cobs_encode(const uint8_t *in, size_t len, uint8_t *out)
{
    size_t code_at = 0, o = 1;
    uint8_t code = 1;
    for (size_t i = 0; i < len; i++) {
        if (in[i] == 0) {
            out[code_at] = code;
            code_at = o++;
            code = 1;
        } else {
            out[o++] = in[i];
            if (++code == 0xFF) {
                out[code_at] = code;
                code_at = o++;
                code = 1;
            }
        }
    }
    out[code_at] = code;
    return o;
}

static int cobs_decode(uint8_t *buf, size_t len)
{
    size_t i = 0, o = 0;
    while (i < len) {
        uint8_t code = buf[i++];
        if (code == 0 || i + code - 1u > len) return -1;
        for (uint8_t k = 1; k < code; k++) buf[o++] = buf[i++];
        if (code != 0xFF && i < len) buf[o++] = 0;
    }
    return (int)o;
}

size_t proto_encode(uint8_t type, const void *payload, size_t len, uint8_t *out, size_t out_cap)
{
    uint8_t raw[PROTO_MAX_RAW];
    if (len > PROTO_MAX_PAYLOAD || out_cap < PROTO_MAX_ENCODED) return 0;
    raw[0] = type;
    if (len) memcpy(&raw[1], payload, len);
    uint16_t crc = crc16(raw, 1 + len);
    raw[1 + len] = (uint8_t)crc;
    raw[2 + len] = (uint8_t)(crc >> 8);
    size_t n = cobs_encode(raw, len + 3, out);
    out[n++] = 0x00;
    return n;
}

int proto_expected_len(uint8_t type)
{
    switch (type) {
    case MSG_STATE:       return (int)sizeof(proto_state_t);
    case MSG_RESET_DTCS:  return 0;
    case MSG_LIST_SLOTS:  return 0;
    case MSG_DUMP_SLOT:   return 1;
    case MSG_ERASE_SLOTS: return 0;
    default:              return -1;
    }
}

proto_rx_result_t proto_rx_byte(proto_rx_t *rx, uint8_t byte, uint8_t *type,
                                const uint8_t **payload, size_t *len)
{
    if (byte != 0x00) {
        if (rx->len < sizeof(rx->buf)) rx->buf[rx->len++] = byte;
        else rx->overflow = true;
        return PROTO_RX_NONE;
    }

    size_t n = rx->len;
    bool overflow = rx->overflow;
    rx->len = 0;
    rx->overflow = false;
    if (n == 0) return PROTO_RX_NONE;
    if (overflow) return PROTO_RX_BAD_FRAME;

    int d = cobs_decode(rx->buf, n);
    if (d < 3) return PROTO_RX_BAD_FRAME;
    uint16_t got = (uint16_t)(rx->buf[d - 2] | (rx->buf[d - 1] << 8));
    if (crc16(rx->buf, (size_t)d - 2u) != got) return PROTO_RX_BAD_CRC;

    *type = rx->buf[0];
    *payload = &rx->buf[1];
    *len = (size_t)d - 3u;
    int want = proto_expected_len(*type);
    if (want < 0 || (size_t)want != *len) return PROTO_RX_BAD_FRAME;
    return PROTO_RX_FRAME;
}
