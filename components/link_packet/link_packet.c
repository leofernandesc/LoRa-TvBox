#include "link_packet.h"

#include <string.h>

static bool valid_fields(const ltv_link_packet_t *p)
{
    return p != NULL &&
           (p->type == LTV_LINK_TYPE_PING || p->type == LTV_LINK_TYPE_PONG) &&
           p->sender_id != 0u &&
           p->sequence != 0u && p->payload_len <= LTV_LINK_PAYLOAD_MAX;
}

static const uint8_t *session_marker(uint8_t type)
{
    static const uint8_t ping[4] = {'P', 'I', 'N', 'G'};
    static const uint8_t pong[4] = {'P', 'O', 'N', 'G'};
    if (type == LTV_LINK_TYPE_PING) return ping;
    if (type == LTV_LINK_TYPE_PONG) return pong;
    return NULL;
}

bool ltv_link_packet_encode(const ltv_link_packet_t *packet,
                            uint8_t *out, size_t capacity, size_t *written)
{
    if (written != NULL) *written = 0;
    if (!valid_fields(packet) || out == NULL || written == NULL) return false;
    const size_t length = LTV_LINK_HEADER_BYTES + packet->payload_len;
    if (capacity < length) return false;

    out[0] = 0x4cu;  /* 'L' */
    out[1] = 0x54u;  /* 'T' */
    out[2] = LTV_LINK_VERSION;
    out[3] = packet->type;
    out[4] = (uint8_t)(packet->sender_id >> 8);
    out[5] = (uint8_t)packet->sender_id;
    out[6] = (uint8_t)(packet->sequence >> 24);
    out[7] = (uint8_t)(packet->sequence >> 16);
    out[8] = (uint8_t)(packet->sequence >> 8);
    out[9] = (uint8_t)packet->sequence;
    out[10] = packet->payload_len;
    if (packet->payload_len != 0u) {
        memcpy(out + LTV_LINK_HEADER_BYTES, packet->payload, packet->payload_len);
    }
    *written = length;
    return true;
}

ltv_link_decode_result_t ltv_link_packet_decode(const uint8_t *bytes,
                                                size_t length,
                                                ltv_link_packet_t *packet)
{
    if (packet == NULL) return LTV_LINK_DECODE_LENGTH;
    memset(packet, 0, sizeof(*packet));
    if (bytes == NULL || length < LTV_LINK_HEADER_BYTES ||
        length > LTV_LINK_FRAME_MAX) return LTV_LINK_DECODE_LENGTH;
    if (bytes[0] != 0x4cu || bytes[1] != 0x54u) return LTV_LINK_DECODE_MAGIC;
    if (bytes[2] != LTV_LINK_VERSION) return LTV_LINK_DECODE_VERSION;
    if (bytes[3] != LTV_LINK_TYPE_PING && bytes[3] != LTV_LINK_TYPE_PONG)
        return LTV_LINK_DECODE_TYPE;

    const uint16_t node_id = ((uint16_t)bytes[4] << 8) | (uint16_t)bytes[5];
    if (node_id == 0u) return LTV_LINK_DECODE_ID;
    const uint32_t sequence = ((uint32_t)bytes[6] << 24) |
                              ((uint32_t)bytes[7] << 16) |
                              ((uint32_t)bytes[8] << 8) | (uint32_t)bytes[9];
    if (sequence == 0u) return LTV_LINK_DECODE_SEQUENCE;
    const uint8_t payload_len = bytes[10];
    if (payload_len > LTV_LINK_PAYLOAD_MAX ||
        length != LTV_LINK_HEADER_BYTES + (size_t)payload_len) {
        return LTV_LINK_DECODE_LENGTH;
    }

    packet->type = bytes[3];
    packet->sender_id = node_id;
    packet->sequence = sequence;
    packet->payload_len = payload_len;
    if (payload_len != 0u) {
        memcpy(packet->payload, bytes + LTV_LINK_HEADER_BYTES, payload_len);
    }
    return LTV_LINK_DECODE_OK;
}

bool ltv_link_session_payload_encode(uint8_t type, uint32_t nonce,
                                     uint8_t out[LTV_LINK_SESSION_PAYLOAD_BYTES])
{
    const uint8_t *marker = session_marker(type);
    if (marker == NULL || nonce == 0u || out == NULL) return false;
    memcpy(out, marker, 4u);
    out[4] = (uint8_t)(nonce >> 24);
    out[5] = (uint8_t)(nonce >> 16);
    out[6] = (uint8_t)(nonce >> 8);
    out[7] = (uint8_t)nonce;
    return true;
}

bool ltv_link_session_payload_decode(uint8_t type, const uint8_t *payload,
                                     size_t length, uint32_t *nonce)
{
    const uint8_t *marker = session_marker(type);
    if (marker == NULL || payload == NULL || nonce == NULL ||
        length != LTV_LINK_SESSION_PAYLOAD_BYTES ||
        memcmp(payload, marker, 4u) != 0) return false;
    const uint32_t decoded = ((uint32_t)payload[4] << 24) |
                             ((uint32_t)payload[5] << 16) |
                             ((uint32_t)payload[6] << 8) |
                             (uint32_t)payload[7];
    if (decoded == 0u) return false;
    *nonce = decoded;
    return true;
}

static void increment_saturated(uint32_t *count, uint32_t add)
{
    const uint32_t max_value = UINT32_MAX;
    *count = (max_value - *count < add) ? max_value : (*count + add);
}

ltv_link_track_result_t ltv_link_tracker_observe(ltv_link_tracker_t *tracker,
                                                const ltv_link_packet_t *packet)
{
    if (tracker == NULL || packet == NULL || tracker->expected_peer_id == 0u ||
        packet->sender_id != tracker->expected_peer_id ||
        packet->sequence == 0u) {
        return LTV_LINK_TRACK_UNEXPECTED_PEER;
    }
    if (tracker->has_sequence && packet->sequence <= tracker->last_sequence) {
        increment_saturated(&tracker->duplicate_or_old, 1u);
        return LTV_LINK_TRACK_DUPLICATE_OR_OLD;
    }
    if (tracker->has_sequence && packet->sequence > tracker->last_sequence + 1u &&
        tracker->last_sequence != UINT32_MAX) {
        increment_saturated(&tracker->skipped_sequences,
                            packet->sequence - tracker->last_sequence - 1u);
    }
    tracker->last_sequence = packet->sequence;
    tracker->has_sequence = true;
    increment_saturated(&tracker->accepted, 1u);
    return LTV_LINK_TRACK_ACCEPTED;
}
