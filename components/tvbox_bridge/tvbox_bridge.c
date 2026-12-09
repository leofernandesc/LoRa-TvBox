#include "tvbox_bridge.h"
#include <string.h>

uint16_t ltv_crc16_ccitt(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int b = 0; b < 8; ++b) {
            if ((crc & 0x8000u) != 0u) {
                crc = (uint16_t)((crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

size_t ltv_cobs_encode(const uint8_t *input, size_t len, uint8_t *output, size_t out_cap)
{
    if (!input || !output || out_cap < (len + (len / 254u) + 2u)) {
        return 0u;
    }
    size_t read_idx = 0u;
    size_t write_idx = 1u;
    size_t code_idx = 0u;
    uint8_t code = 1u;

    while (read_idx < len) {
        if (input[read_idx] == 0u) {
            output[code_idx] = code;
            code = 1u;
            code_idx = write_idx++;
            read_idx++;
        } else {
            output[write_idx++] = input[read_idx++];
            code++;
            if (code == 0xFFu) {
                output[code_idx] = code;
                code = 1u;
                code_idx = write_idx++;
            }
        }
    }
    output[code_idx] = code;
    return write_idx;
}

size_t ltv_cobs_decode(const uint8_t *input, size_t len, uint8_t *output, size_t out_cap)
{
    if (!input || !output || len == 0u) {
        return 0u;
    }
    size_t read_idx = 0u;
    size_t write_idx = 0u;

    while (read_idx < len) {
        uint8_t code = input[read_idx];
        if (code == 0u || (read_idx + code > len && code != 1u)) {
            return 0u;
        }
        read_idx++;
        for (uint8_t i = 1u; i < code; ++i) {
            if (write_idx >= out_cap) {
                return 0u;
            }
            output[write_idx++] = input[read_idx++];
        }
        if (code != 0xFFu && read_idx < len) {
            if (write_idx >= out_cap) {
                return 0u;
            }
            output[write_idx++] = 0u;
        }
    }
    return write_idx;
}

size_t ltv_tvb_pack_frame(uint8_t msg_type, uint8_t seq,
                          const uint8_t *body, size_t body_len,
                          uint8_t *out_wire, size_t out_cap)
{
    if ((!body && body_len > 0u) || body_len > LTV_TVB_MAX_BODY_BYTES || !out_wire) {
        return 0u;
    }
    uint8_t raw[LTV_TVB_MAX_RAW_FRAME];
    raw[0] = msg_type;
    raw[1] = seq;
    if (body_len > 0u) {
        memcpy(&raw[2], body, body_len);
    }
    uint16_t crc = ltv_crc16_ccitt(raw, 2u + body_len);
    raw[2u + body_len] = (uint8_t)(crc >> 8);
    raw[3u + body_len] = (uint8_t)(crc & 0xFFu);

    size_t cobs_len = ltv_cobs_encode(raw, 4u + body_len, out_wire, out_cap);
    if (cobs_len == 0u || cobs_len + 1u > out_cap) {
        return 0u;
    }
    out_wire[cobs_len] = 0x00u; /* Delimiter */
    return cobs_len + 1u;
}

bool ltv_tvb_unpack_frame(const uint8_t *in_wire, size_t wire_len,
                          uint8_t *out_msg_type, uint8_t *out_seq,
                          uint8_t *out_body, size_t body_cap, size_t *out_body_len)
{
    if (!in_wire || wire_len < 5u || !out_msg_type || !out_seq || !out_body_len) {
        return false;
    }
    size_t enc_len = (in_wire[wire_len - 1u] == 0x00u) ? (wire_len - 1u) : wire_len;
    uint8_t raw[LTV_TVB_MAX_RAW_FRAME];
    size_t raw_len = ltv_cobs_decode(in_wire, enc_len, raw, sizeof(raw));
    if (raw_len < 4u) {
        return false;
    }
    size_t blen = raw_len - 4u;
    if (blen > body_cap) {
        return false;
    }
    uint16_t rx_crc = (uint16_t)(((uint16_t)raw[2u + blen] << 8) | raw[3u + blen]);
    uint16_t calc_crc = ltv_crc16_ccitt(raw, 2u + blen);
    if (rx_crc != calc_crc) {
        return false;
    }
    *out_msg_type = raw[0];
    *out_seq = raw[1];
    *out_body_len = blen;
    if (blen > 0u && out_body) {
        memcpy(out_body, &raw[2], blen);
    }
    return true;
}

size_t ltv_tvb_encode_record(const ltv_tvb_record_t *r, uint8_t *out, size_t cap)
{
    if (!r || !out || !r->origin_id || !r->bundle_seq || !r->frag_total ||
        r->frag_idx >= r->frag_total || r->priority > 3u ||
        r->payload_len > LTV_TVB_RECORD_PAYLOAD_MAX ||
        cap < LTV_TVB_RECORD_HEADER_BYTES + (size_t)r->payload_len) return 0u;
    out[0] = (uint8_t)(r->origin_id >> 8); out[1] = (uint8_t)r->origin_id;
    for (size_t i = 0; i < 4u; ++i) {
        out[2u+i] = (uint8_t)(r->bundle_seq >> (24u-8u*i));
        out[9u+i] = (uint8_t)(r->created_at_s >> (24u-8u*i));
    }
    out[6] = r->frag_idx; out[7] = r->frag_total; out[8] = r->priority;
    memcpy(out + LTV_TVB_RECORD_HEADER_BYTES, r->payload, r->payload_len);
    return LTV_TVB_RECORD_HEADER_BYTES + (size_t)r->payload_len;
}

bool ltv_tvb_decode_record(const uint8_t *body, size_t len, ltv_tvb_record_t *r)
{
    if (!body || !r || len < LTV_TVB_RECORD_HEADER_BYTES ||
        len > LTV_TVB_RECORD_MAX_BYTES) return false;
    memset(r, 0, sizeof(*r));
    r->origin_id = (uint16_t)(((uint16_t)body[0] << 8) | body[1]);
    for (size_t i = 0; i < 4u; ++i) {
        r->bundle_seq = (r->bundle_seq << 8) | body[2u+i];
        r->created_at_s = (r->created_at_s << 8) | body[9u+i];
    }
    r->frag_idx = body[6]; r->frag_total = body[7]; r->priority = body[8];
    r->payload_len = (uint8_t)(len - LTV_TVB_RECORD_HEADER_BYTES);
    if (!r->origin_id || !r->bundle_seq || !r->frag_total ||
        r->frag_idx >= r->frag_total || r->priority > 3u) return false;
    memcpy(r->payload, body + LTV_TVB_RECORD_HEADER_BYTES, r->payload_len);
    return true;
}
