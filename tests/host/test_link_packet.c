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
    puts("PASS: experimental link codec, bounds, vectors, peer and sequence tracking");
    return 0;
}
