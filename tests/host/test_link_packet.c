#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "link_packet.h"

int main(void)
{
    ltv_link_packet_t input = {
        .type = LTV_LINK_TYPE_PING, .sender_id = 2u,
        .sequence = 0x01020304u, .payload_len = 4u,
        .payload = {0x00, 0xff, 0x12, 0x34}
    };
    uint8_t bytes[LTV_LINK_FRAME_MAX + 1] = {0};
    size_t written = 100u;
    assert(!ltv_link_packet_encode(NULL, bytes, sizeof(bytes), &written));
    assert(written == 0u);
    assert(!ltv_link_packet_encode(&input, bytes, 14u, &written));
    assert(written == 0u);
    assert(ltv_link_packet_encode(&input, bytes, sizeof(bytes), &written));
    assert(written == 15u);
    const uint8_t expected[] = {
        0x4c, 0x54, 0x01, 0x01, 0x00, 0x02,
        0x01, 0x02, 0x03, 0x04, 0x04,
        0x00, 0xff, 0x12, 0x34
    };
    assert(memcmp(bytes, expected, sizeof(expected)) == 0);
    ltv_link_packet_t decoded;
    assert(ltv_link_packet_decode(bytes, written, &decoded) == LTV_LINK_DECODE_OK);
    assert(decoded.sender_id == input.sender_id);
    assert(decoded.sequence == input.sequence);
    assert(decoded.payload_len == input.payload_len);
    assert(memcmp(decoded.payload, input.payload, input.payload_len) == 0);

    for (size_t n = 0; n < written; ++n)
        assert(ltv_link_packet_decode(bytes, n, &decoded) != LTV_LINK_DECODE_OK);
    assert(ltv_link_packet_decode(NULL, written, &decoded) == LTV_LINK_DECODE_LENGTH);
    assert(ltv_link_packet_decode(bytes, written, NULL) == LTV_LINK_DECODE_LENGTH);
    bytes[0] ^= 1u;
    assert(ltv_link_packet_decode(bytes, written, &decoded) == LTV_LINK_DECODE_MAGIC);
    bytes[0] ^= 1u;
    bytes[2] = 2u;
    assert(ltv_link_packet_decode(bytes, written, &decoded) == LTV_LINK_DECODE_VERSION);
    bytes[2] = 1u;
    bytes[3] = 0xffu;
    assert(ltv_link_packet_decode(bytes, written, &decoded) == LTV_LINK_DECODE_TYPE);
    bytes[3] = 1u;
    bytes[5] = 0u;
    assert(ltv_link_packet_decode(bytes, written, &decoded) == LTV_LINK_DECODE_ID);
    bytes[5] = 2u;
    memset(bytes + 6, 0, 4);
    assert(ltv_link_packet_decode(bytes, written, &decoded) == LTV_LINK_DECODE_SEQUENCE);
    memcpy(bytes + 6, expected + 6, 4);
    bytes[10] = 33u;
    assert(ltv_link_packet_decode(bytes, written, &decoded) == LTV_LINK_DECODE_LENGTH);
    bytes[10] = 4u;
    assert(ltv_link_packet_decode(bytes, written + 1u, &decoded) == LTV_LINK_DECODE_LENGTH);

    input.payload_len = 32u;
    for (size_t i = 0; i < 32u; ++i) input.payload[i] = (uint8_t)i;
    assert(ltv_link_packet_encode(&input, bytes, sizeof(bytes), &written));
    assert(written == LTV_LINK_FRAME_MAX);
    assert(ltv_link_packet_decode(bytes, written, &decoded) == LTV_LINK_DECODE_OK);
    input.payload_len = 33u;
    assert(!ltv_link_packet_encode(&input, bytes, sizeof(bytes), &written));

    /* Preserve the 15-byte legacy PING while adding the 19-byte session PING/PONG. */
    input = (ltv_link_packet_t){.type=LTV_LINK_TYPE_PING, .sender_id=1u,
                                .sequence=1u, .payload_len=4u,
                                .payload={'P','I','N','G'}};
    assert(ltv_link_packet_encode(&input, bytes, sizeof(bytes), &written));
    assert(written == 15u);
    assert(ltv_link_packet_decode(bytes, written, &decoded) == LTV_LINK_DECODE_OK);
    assert(decoded.type == LTV_LINK_TYPE_PING && decoded.payload_len == 4u);

    uint8_t session_payload[LTV_LINK_SESSION_PAYLOAD_BYTES] = {0};
    assert(ltv_link_session_payload_encode(LTV_LINK_TYPE_PING, 0x12345678u,
                                           session_payload));
    input.payload_len = sizeof(session_payload);
    memcpy(input.payload, session_payload, sizeof(session_payload));
    assert(ltv_link_packet_encode(&input, bytes, sizeof(bytes), &written));
    const uint8_t ping_vector[19] = {
        0x4c,0x54,0x01,0x01,0x00,0x01,0x00,0x00,0x00,0x01,0x08,
        0x50,0x49,0x4e,0x47,0x12,0x34,0x56,0x78
    };
    assert(written == sizeof(ping_vector));
    assert(memcmp(bytes, ping_vector, sizeof(ping_vector)) == 0);
    assert(ltv_link_packet_decode(bytes, written, &decoded) == LTV_LINK_DECODE_OK);
    uint32_t nonce = 0u;
    assert(ltv_link_session_payload_decode(decoded.type, decoded.payload,
                                           decoded.payload_len, &nonce));
    assert(nonce == 0x12345678u);

    input.type = LTV_LINK_TYPE_PONG;
    input.sender_id = 2u;
    assert(ltv_link_session_payload_encode(LTV_LINK_TYPE_PONG, nonce,
                                           session_payload));
    memcpy(input.payload, session_payload, sizeof(session_payload));
    assert(ltv_link_packet_encode(&input, bytes, sizeof(bytes), &written));
    const uint8_t pong_vector[19] = {
        0x4c,0x54,0x01,0x02,0x00,0x02,0x00,0x00,0x00,0x01,0x08,
        0x50,0x4f,0x4e,0x47,0x12,0x34,0x56,0x78
    };
    assert(written == sizeof(pong_vector));
    assert(memcmp(bytes, pong_vector, sizeof(pong_vector)) == 0);
    assert(ltv_link_packet_decode(bytes, written, &decoded) == LTV_LINK_DECODE_OK);
    assert(decoded.type == LTV_LINK_TYPE_PONG);
    assert(ltv_link_session_payload_decode(decoded.type, decoded.payload,
                                           decoded.payload_len, &nonce));
    assert(nonce == 0x12345678u);
    assert(!ltv_link_session_payload_encode(LTV_LINK_TYPE_PONG, 0u,
                                            session_payload));
    assert(!ltv_link_session_payload_encode(0xffu, 1u, session_payload));
    assert(!ltv_link_session_payload_decode(LTV_LINK_TYPE_PONG, ping_vector + 11,
                                            8u, &nonce));
    uint8_t bad_nonce[LTV_LINK_SESSION_PAYLOAD_BYTES] = {'P','I','N','G',0,0,0,0};
    assert(!ltv_link_session_payload_decode(LTV_LINK_TYPE_PING, bad_nonce,
                                            sizeof(bad_nonce), &nonce));
    assert(!ltv_link_session_payload_decode(LTV_LINK_TYPE_PING, bad_nonce,
                                            7u, &nonce));

    ltv_link_tracker_t tracker = {.expected_peer_id = 2u};
    input.payload_len = 0u;
    input.sender_id = 1u;
    input.sequence = 1u;
    assert(ltv_link_tracker_observe(&tracker, &input) == LTV_LINK_TRACK_UNEXPECTED_PEER);
    input.sender_id = 2u;
    assert(ltv_link_tracker_observe(&tracker, &input) == LTV_LINK_TRACK_ACCEPTED);
    assert(ltv_link_tracker_observe(&tracker, &input) == LTV_LINK_TRACK_DUPLICATE_OR_OLD);
    input.sequence = 4u;
    assert(ltv_link_tracker_observe(&tracker, &input) == LTV_LINK_TRACK_ACCEPTED);
    assert(tracker.accepted == 2u && tracker.duplicate_or_old == 1u);
    assert(tracker.skipped_sequences == 2u);
    input.sequence = 2u;
    assert(ltv_link_tracker_observe(&tracker, &input) == LTV_LINK_TRACK_DUPLICATE_OR_OLD);
    assert(tracker.last_sequence == 4u);
    input.sequence = UINT32_MAX;
    assert(ltv_link_tracker_observe(&tracker, &input) == LTV_LINK_TRACK_ACCEPTED);
    input.sequence = 1u;
    assert(ltv_link_tracker_observe(&tracker, &input) == LTV_LINK_TRACK_DUPLICATE_OR_OLD);

    input = (ltv_link_packet_t){
        .type = LTV_LINK_TYPE_ACK_DURABLE, .sender_id = 2u,
        .sequence = 9u, .payload_len = 2u, .payload = {0u, 1u}
    };
    assert(ltv_link_packet_encode(&input, bytes, sizeof(bytes), &written));
    assert(written == LTV_LINK_HEADER_BYTES + LTV_LINK_ACK_PAYLOAD_BYTES);
    assert(bytes[3] == LTV_LINK_TYPE_ACK_DURABLE);
    assert(ltv_link_packet_decode(bytes, written, &decoded) == LTV_LINK_DECODE_OK);
    assert(decoded.type == LTV_LINK_TYPE_ACK_DURABLE &&
           decoded.sender_id == 2u && decoded.sequence == 9u &&
           decoded.payload[0] == 0u && decoded.payload[1] == 1u);
    puts("PASS: experimental link codec, bounds, vectors, peer and sequence tracking");
    return 0;
}
