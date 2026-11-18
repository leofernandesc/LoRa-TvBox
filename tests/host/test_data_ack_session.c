#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "link_packet.h"
#include "link_session.h"

#define ACK_TIMEOUT_US 2000000u
#define ARM_TIMEOUT_US 180000000u

static const uint8_t app_message[] = "LTV2B2M:HELLO";

static ltv_link_packet_t make_data(uint16_t origin, uint16_t destination,
                                   uint32_t sequence,
                                   const uint8_t *content, size_t content_len)
{
    ltv_link_packet_t packet = {
        .type = LTV_LINK_TYPE_DATA,
        .sender_id = origin,
        .sequence = sequence
    };
    assert(ltv_link_data_payload_encode(destination, content, content_len,
                                        packet.payload, sizeof(packet.payload),
                                        &packet.payload_len));
    return packet;
}

static ltv_link_packet_t make_ack(uint16_t ack_sender, uint16_t data_origin,
                                  uint32_t sequence)
{
    ltv_link_packet_t packet = {
        .type = LTV_LINK_TYPE_ACK,
        .sender_id = ack_sender,
        .sequence = sequence,
        .payload_len = LTV_LINK_ACK_PAYLOAD_BYTES
    };
    assert(ltv_link_ack_payload_encode(data_origin, packet.payload));
    return packet;
}

static ltv_radio_event_t rx_event(const ltv_link_packet_t *packet, bool crc_ok)
{
    ltv_radio_event_t event = {.kind = LTV_EVENT_RX, .crc_ok = crc_ok};
    size_t written = 0u;
    assert(ltv_link_packet_encode(packet, event.bytes, sizeof(event.bytes),
                                  &written));
    event.length = written;
    return event;
}

static void test_data_codec_vectors_and_bounds(void)
{
    ltv_link_packet_t data = make_data(1u, 2u, 1u, app_message,
                                       sizeof(app_message) - 1u);
    uint8_t frame[LTV_LINK_FRAME_MAX] = {0};
    size_t written = 0u;
    assert(ltv_link_packet_encode(&data, frame, sizeof(frame), &written));
    const uint8_t expected_data[] = {
        0x4c,0x54,0x01,0x03,0x00,0x01,0x00,0x00,0x00,0x01,0x0f,
        0x00,0x02,'L','T','V','2','B','2','M',':','H','E','L','L','O'
    };
    assert(written == sizeof(expected_data));
    assert(memcmp(frame, expected_data, sizeof(expected_data)) == 0);

    ltv_link_packet_t decoded = {0};
    assert(ltv_link_packet_decode(frame, written, &decoded) == LTV_LINK_DECODE_OK);
    assert(decoded.type == LTV_LINK_TYPE_DATA && decoded.sender_id == 1u &&
           decoded.sequence == 1u);
    ltv_link_data_payload_t payload = {0};
    assert(ltv_link_data_payload_decode(decoded.payload, decoded.payload_len,
                                        &payload));
    assert(payload.destination_id == 2u &&
           payload.content_len == sizeof(app_message) - 1u &&
           memcmp(payload.content, app_message, payload.content_len) == 0);

    ltv_link_packet_t ack = make_ack(2u, 1u, 1u);
    assert(ltv_link_packet_encode(&ack, frame, sizeof(frame), &written));
    const uint8_t expected_ack[] = {
        0x4c,0x54,0x01,0x04,0x00,0x02,0x00,0x00,0x00,0x01,0x02,0x00,0x01
    };
    assert(written == sizeof(expected_ack));
    assert(memcmp(frame, expected_ack, sizeof(expected_ack)) == 0);
    assert(ltv_link_packet_decode(frame, written, &decoded) == LTV_LINK_DECODE_OK);
    uint16_t data_origin = 0u;
    assert(ltv_link_ack_payload_decode(decoded.payload, decoded.payload_len,
                                       &data_origin));
    assert(data_origin == 1u && decoded.sequence == 1u);

    uint8_t encoded[LTV_LINK_PAYLOAD_MAX] = {0};
    uint8_t encoded_len = 0u;
    assert(!ltv_link_data_payload_encode(0u, app_message,
                                         sizeof(app_message) - 1u,
                                         encoded, sizeof(encoded), &encoded_len));
    assert(encoded_len == 0u);
    uint8_t max_content[LTV_LINK_DATA_CONTENT_MAX];
    memset(max_content, 0xa5, sizeof(max_content));
    assert(ltv_link_data_payload_encode(2u, max_content, sizeof(max_content),
                                        encoded, sizeof(encoded), &encoded_len));
    assert(encoded_len == LTV_LINK_PAYLOAD_MAX);
    assert(!ltv_link_data_payload_encode(2u, max_content,
                                         sizeof(max_content) + 1u,
                                         encoded, sizeof(encoded), &encoded_len));
    assert(!ltv_link_data_payload_decode(encoded, 2u, &payload));
    encoded[0] = 0u;
    encoded[1] = 0u;
    assert(!ltv_link_data_payload_decode(encoded, encoded_len, &payload));
    assert(!ltv_link_ack_payload_encode(0u, encoded));
    assert(!ltv_link_ack_payload_decode(encoded, 1u, &data_origin));
    encoded[0] = 0u;
    encoded[1] = 0u;
    assert(!ltv_link_ack_payload_decode(encoded, 2u, &data_origin));
    puts("PASS: DATA/ACK wire vectors, bounds and application payload codec");
}

static void test_one_data_ack_exchange_and_duplicate(void)
{
    ltv_link_session_t a = {0}, b = {0};
    assert(ltv_link_session_init_data_ack(&a, LTV_LINK_SESSION_INITIATOR,
                                          1u, 2u));
    assert(ltv_link_session_init_data_ack(&b, LTV_LINK_SESSION_RESPONDER,
                                          2u, 1u));
    ltv_link_packet_t data = {0}, ack = {0};
    assert(ltv_link_session_start_data_ack(&a, 2u, 1u, app_message,
                                           sizeof(app_message) - 1u, &data));
    assert(data.type == LTV_LINK_TYPE_DATA && data.sender_id == 1u &&
           data.sequence == 1u && a.tx_attempts == 1u);
    ltv_radio_event_t received = rx_event(&data, true);
    assert(ltv_link_session_receive(&b, &received, 1000u) ==
           LTV_LINK_SESSION_RX_REJECT_STATE); /* no ARM, no response */
    assert(b.tx_attempts == 0u);
    assert(ltv_link_session_arm(&b, 2000u, ARM_TIMEOUT_US));
    assert(ltv_link_session_receive(&b, &received, 3000u) ==
           LTV_LINK_SESSION_RX_DATA_ACCEPTED);
    assert(b.accepted_rx == 1u && b.tx_attempts == 0u);
    assert(ltv_link_session_receive(&b, &received, 4000u) ==
           LTV_LINK_SESSION_RX_DUPLICATE);
    assert(b.duplicate_rx == 1u && b.tx_attempts == 0u);
    assert(ltv_link_session_poll(&b, 102999u, &ack) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(ltv_link_session_poll(&b, 103000u, &ack) ==
           LTV_LINK_SESSION_ACTION_SEND_ACK);
    assert(ack.type == LTV_LINK_TYPE_ACK && ack.sender_id == 2u &&
           ack.sequence == 1u && ack.payload_len == LTV_LINK_ACK_PAYLOAD_BYTES);
    uint16_t origin = 0u;
    assert(ltv_link_ack_payload_decode(ack.payload, ack.payload_len, &origin));
    assert(origin == 1u && b.tx_attempts == 1u && !b.authorization_armed);
    assert(ltv_link_session_receive(&b, &received, 104000u) ==
           LTV_LINK_SESSION_RX_DUPLICATE);
    assert(ltv_link_session_poll(&b, 200000u, &data) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(b.tx_attempts == 1u);
    assert(ltv_link_session_tx_done(&b, 110000u));
    assert(b.state == LTV_LINK_SESSION_COMPLETE);

    assert(ltv_link_session_tx_done(&a, 120000u));
    assert(a.state == LTV_LINK_SESSION_WAIT_ACK);
    received = rx_event(&ack, true);
    assert(ltv_link_session_receive(&a, &received, 130000u) ==
           LTV_LINK_SESSION_RX_ACK_ACCEPTED);
    assert(a.state == LTV_LINK_SESSION_COMPLETE && a.accepted_rx == 1u);
    assert(ltv_link_session_receive(&a, &received, 140000u) ==
           LTV_LINK_SESSION_RX_DUPLICATE);
    assert(a.tx_attempts == 1u && b.tx_attempts == 1u);
    puts("PASS: one DATA/ACK exchange, manual authorization and duplicate suppression");
}

static void test_data_rejections_and_ack_correlation(void)
{
    ltv_link_session_t b = {0};
    assert(ltv_link_session_init_data_ack(&b, LTV_LINK_SESSION_RESPONDER,
                                          2u, 1u));
    assert(ltv_link_session_arm(&b, 0u, ARM_TIMEOUT_US));
    ltv_link_packet_t packet = make_data(9u, 2u, 1u, app_message,
                                         sizeof(app_message) - 1u);
    ltv_radio_event_t event = rx_event(&packet, true);
    assert(ltv_link_session_receive(&b, &event, 100u) ==
           LTV_LINK_SESSION_RX_REJECT_PEER);
    packet = make_data(1u, 3u, 1u, app_message, sizeof(app_message) - 1u);
    event = rx_event(&packet, true);
    assert(ltv_link_session_receive(&b, &event, 200u) ==
           LTV_LINK_SESSION_RX_REJECT_DESTINATION);
    packet = make_data(1u, 2u, 1u, app_message, sizeof(app_message) - 1u);
    event = rx_event(&packet, false);
    assert(ltv_link_session_receive(&b, &event, 300u) ==
           LTV_LINK_SESSION_RX_REJECT_CRC);
    event = rx_event(&packet, true);
    --event.length;
    assert(ltv_link_session_receive(&b, &event, 400u) ==
           LTV_LINK_SESSION_RX_REJECT_LENGTH);
    event = rx_event(&packet, true);
    event.bytes[3] = LTV_LINK_TYPE_PONG;
    assert(ltv_link_session_receive(&b, &event, 500u) ==
           LTV_LINK_SESSION_RX_REJECT_TYPE);
    event = rx_event(&packet, true);
    event.bytes[2] = 2u;
    assert(ltv_link_session_receive(&b, &event, 600u) ==
           LTV_LINK_SESSION_RX_REJECT_VERSION);
    packet = (ltv_link_packet_t){.type=LTV_LINK_TYPE_DATA, .sender_id=1u,
                                 .sequence=1u, .payload_len=2u,
                                 .payload={0x00,0x02}};
    event = rx_event(&packet, true);
    assert(ltv_link_session_receive(&b, &event, 700u) ==
           LTV_LINK_SESSION_RX_REJECT_LENGTH);
    assert(b.state == LTV_LINK_SESSION_ARMED && b.tx_attempts == 0u);

    ltv_link_session_t a = {0};
    assert(ltv_link_session_init_data_ack(&a, LTV_LINK_SESSION_INITIATOR,
                                          1u, 2u));
    ltv_link_packet_t data = {0};
    assert(ltv_link_session_start_data_ack(&a, 2u, 1u, app_message,
                                           sizeof(app_message) - 1u, &data));
    assert(ltv_link_session_tx_done(&a, 1000u));
    packet = make_ack(9u, 1u, 1u);
    event = rx_event(&packet, true);
    assert(ltv_link_session_receive(&a, &event, 1100u) ==
           LTV_LINK_SESSION_RX_REJECT_PEER);
    packet = make_ack(2u, 1u, 2u);
    event = rx_event(&packet, true);
    assert(ltv_link_session_receive(&a, &event, 1200u) ==
           LTV_LINK_SESSION_RX_REJECT_SEQUENCE);
    packet = make_ack(2u, 7u, 1u);
    event = rx_event(&packet, true);
    assert(ltv_link_session_receive(&a, &event, 1300u) ==
           LTV_LINK_SESSION_RX_REJECT_MESSAGE_ID);
    packet = make_data(2u, 1u, 1u, app_message, sizeof(app_message) - 1u);
    event = rx_event(&packet, true);
    assert(ltv_link_session_receive(&a, &event, 1400u) ==
           LTV_LINK_SESSION_RX_REJECT_TYPE);
    packet = make_ack(2u, 1u, 1u);
    event = rx_event(&packet, false);
    assert(ltv_link_session_receive(&a, &event, 1500u) ==
           LTV_LINK_SESSION_RX_REJECT_CRC);
    assert(a.state == LTV_LINK_SESSION_WAIT_ACK && a.accepted_rx == 0u &&
           a.tx_attempts == 1u);
    puts("PASS: DATA peer/destination/CRC/length checks and ACK identity correlation");
}

static void test_conflicting_duplicate_timeout_and_abort(void)
{
    ltv_link_session_t b = {0};
    assert(ltv_link_session_init_data_ack(&b, LTV_LINK_SESSION_RESPONDER,
                                          2u, 1u));
    assert(ltv_link_session_arm(&b, 0u, ARM_TIMEOUT_US));
    ltv_link_packet_t data = make_data(1u, 2u, 1u, app_message,
                                       sizeof(app_message) - 1u);
    ltv_radio_event_t event = rx_event(&data, true);
    assert(ltv_link_session_receive(&b, &event, 1u) ==
           LTV_LINK_SESSION_RX_DATA_ACCEPTED);
    static const uint8_t changed[] = "LTV2B2M:OTHER";
    ltv_link_packet_t conflict = make_data(1u, 2u, 1u, changed,
                                           sizeof(changed) - 1u);
    event = rx_event(&conflict, true);
    assert(ltv_link_session_receive(&b, &event, 2u) ==
           LTV_LINK_SESSION_RX_REJECT_MESSAGE_ID);
    ltv_link_packet_t reply = {0};
    assert(ltv_link_session_poll(&b, 100001u, &reply) ==
           LTV_LINK_SESSION_ACTION_SEND_ACK);
    assert(b.tx_attempts == 1u);
    assert(ltv_link_session_tx_failed(&b, false));
    assert(b.state == LTV_LINK_SESSION_ERROR);
    assert(ltv_link_session_poll(&b, 500000u, &reply) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(b.tx_attempts == 1u);

    ltv_link_session_t a = {0};
    assert(ltv_link_session_init_data_ack(&a, LTV_LINK_SESSION_INITIATOR,
                                          1u, 2u));
    ltv_link_packet_t request = {0};
    assert(ltv_link_session_start_data_ack(&a, 2u, 1u, app_message,
                                           sizeof(app_message) - 1u, &request));
    assert(ltv_link_session_tx_done(&a, 1000u));
    assert(ltv_link_session_poll(&a, 1000u + ACK_TIMEOUT_US, &reply) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(a.state == LTV_LINK_SESSION_TIMEOUT && a.tx_attempts == 1u);
    assert(!ltv_link_session_start_data_ack(&a, 2u, 2u, app_message,
                                            sizeof(app_message) - 1u, &request));

    ltv_link_session_t aborted = {0};
    assert(ltv_link_session_init_data_ack(&aborted, LTV_LINK_SESSION_INITIATOR,
                                          1u, 2u));
    assert(ltv_link_session_start_data_ack(&aborted, 2u, 1u, app_message,
                                           sizeof(app_message) - 1u, &request));
    assert(ltv_link_session_abort(&aborted));
    assert(ltv_link_session_abort(&aborted));
    assert(aborted.state == LTV_LINK_SESSION_ABORTED);
    assert(!ltv_link_session_tx_done(&aborted, 2u));
    puts("PASS: conflicting duplicate, no retry, ACK timeout and terminal abort");
}

int main(void)
{
    test_data_codec_vectors_and_bounds();
    test_one_data_ack_exchange_and_duplicate();
    test_data_rejections_and_ack_correlation();
    test_conflicting_duplicate_timeout_and_abort();
    return 0;
}
