#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "link_session.h"

#define NONCE 0x12345678u
#define ARM_WINDOW_US 180000000u

static ltv_radio_event_t rx_event(const ltv_link_packet_t *packet, bool crc_ok)
{
    ltv_radio_event_t event = {.kind=LTV_EVENT_RX, .crc_ok=crc_ok, .simulated=true};
    size_t length = 0u;
    assert(ltv_link_packet_encode(packet, event.bytes, sizeof(event.bytes), &length));
    event.length = length;
    return event;
}

static ltv_link_packet_t make_packet(uint8_t type, uint16_t sender,
                                     uint32_t sequence, uint32_t nonce)
{
    ltv_link_packet_t packet = {
        .type=type, .sender_id=sender, .sequence=sequence,
        .payload_len=LTV_LINK_SESSION_PAYLOAD_BYTES
    };
    assert(ltv_link_session_payload_encode(type, nonce, packet.payload));
    return packet;
}

static void test_success_and_duplicate(void)
{
    ltv_link_session_t a = {0}, b = {0};
    assert(ltv_link_session_init(&a, LTV_LINK_SESSION_INITIATOR, 1u, 2u));
    assert(ltv_link_session_init(&b, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    ltv_link_packet_t ping = {0}, pong = {0};

    /* No boot/startup work can send; responder receives nothing until ARM. */
    assert(ltv_link_session_poll(&b, 0u, &pong) == LTV_LINK_SESSION_ACTION_NONE);
    assert(a.tx_attempts == 0u && b.tx_attempts == 0u);
    assert(ltv_link_session_arm(&b, 0u, ARM_WINDOW_US));
    assert(ltv_link_session_start(&a, NONCE, &ping));
    assert(a.tx_attempts == 1u && ping.type == LTV_LINK_TYPE_PING);
    assert(ping.sequence == 1u && ping.sender_id == 1u && ping.payload_len == 8u);
    const uint8_t expected_ping[19] = {
        0x4c,0x54,0x01,0x01,0x00,0x01,0x00,0x00,0x00,0x01,0x08,
        0x50,0x49,0x4e,0x47,0x12,0x34,0x56,0x78
    };
    uint8_t frame[LTV_LINK_FRAME_MAX] = {0};
    size_t length = 0u;
    assert(ltv_link_packet_encode(&ping, frame, sizeof(frame), &length));
    assert(length == sizeof(expected_ping) &&
           memcmp(frame, expected_ping, sizeof(expected_ping)) == 0);
    assert(!ltv_link_session_start(&a, NONCE + 1u, &ping));
    assert(ltv_link_session_tx_done(&a, 10000u)); /* after hardware returns to RX */

    const ltv_radio_event_t ping_rx = rx_event(&ping, true);
    assert(ltv_link_session_receive(&b, &ping_rx, 20000u) ==
           LTV_LINK_SESSION_RX_PING_ACCEPTED);
    assert(b.state == LTV_LINK_SESSION_RESPONSE_DELAY && b.tx_attempts == 0u);
    assert(ltv_link_session_receive(&b, &ping_rx, 30000u) ==
           LTV_LINK_SESSION_RX_DUPLICATE);
    assert(b.tx_attempts == 0u && b.duplicate_rx == 1u);
    assert(ltv_link_session_poll(&b, 119999u, &pong) == LTV_LINK_SESSION_ACTION_NONE);
    assert(b.tx_attempts == 0u);
    assert(ltv_link_session_poll(&b, 120000u, &pong) ==
           LTV_LINK_SESSION_ACTION_SEND_PONG);
    assert(b.tx_attempts == 1u && !b.authorization_armed);
    assert(pong.type == LTV_LINK_TYPE_PONG && pong.sender_id == 2u &&
           pong.sequence == 1u && pong.payload_len == 8u);
    const uint8_t expected_pong[19] = {
        0x4c,0x54,0x01,0x02,0x00,0x02,0x00,0x00,0x00,0x01,0x08,
        0x50,0x4f,0x4e,0x47,0x12,0x34,0x56,0x78
    };
    assert(ltv_link_packet_encode(&pong, frame, sizeof(frame), &length));
    assert(length == sizeof(expected_pong) &&
           memcmp(frame, expected_pong, sizeof(expected_pong)) == 0);
    assert(ltv_link_session_tx_done(&b, 140000u));
    assert(b.state == LTV_LINK_SESSION_COMPLETE);

    const ltv_radio_event_t pong_rx = rx_event(&pong, true);
    assert(ltv_link_session_receive(&a, &pong_rx, 180000u) ==
           LTV_LINK_SESSION_RX_PONG_ACCEPTED);
    assert(a.state == LTV_LINK_SESSION_COMPLETE && a.accepted_rx == 1u);
    assert(ltv_link_session_receive(&a, &pong_rx, 190000u) ==
           LTV_LINK_SESSION_RX_DUPLICATE);
    assert(a.tx_attempts == 1u && b.tx_attempts == 1u);
    assert(!ltv_link_session_start(&a, NONCE + 2u, &ping));
    assert(!ltv_link_session_arm(&b, 200000u, ARM_WINDOW_US));
}

static void test_rejections_and_safety(void)
{
    ltv_link_session_t b = {0};
    assert(ltv_link_session_init(&b, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    ltv_link_packet_t ping = make_packet(LTV_LINK_TYPE_PING, 1u, 1u, NONCE);
    ltv_radio_event_t event = rx_event(&ping, true);
    assert(ltv_link_session_receive(&b, &event, 0u) ==
           LTV_LINK_SESSION_RX_REJECT_STATE); /* disarmed */
    assert(b.tx_attempts == 0u);
    assert(ltv_link_session_arm(&b, 0u, ARM_WINDOW_US));

    ltv_link_packet_t bad = make_packet(LTV_LINK_TYPE_PING, 3u, 1u, NONCE);
    event = rx_event(&bad, true);
    assert(ltv_link_session_receive(&b, &event, 1000u) ==
           LTV_LINK_SESSION_RX_REJECT_PEER);
    bad = make_packet(LTV_LINK_TYPE_PING, 1u, 2u, NONCE);
    event = rx_event(&bad, true);
    assert(ltv_link_session_receive(&b, &event, 2000u) ==
           LTV_LINK_SESSION_RX_REJECT_SEQUENCE);
    bad = make_packet(LTV_LINK_TYPE_PONG, 1u, 1u, NONCE);
    event = rx_event(&bad, true);
    assert(ltv_link_session_receive(&b, &event, 3000u) ==
           LTV_LINK_SESSION_RX_REJECT_TYPE);
    event = rx_event(&ping, false);
    assert(ltv_link_session_receive(&b, &event, 4000u) ==
           LTV_LINK_SESSION_RX_REJECT_CRC);
    event = rx_event(&ping, true);
    --event.length; /* header payload length no longer matches the actual frame */
    assert(ltv_link_session_receive(&b, &event, 5000u) ==
           LTV_LINK_SESSION_RX_REJECT_LENGTH);
    event = rx_event(&ping, true);
    event.bytes[2] = 2u;
    assert(ltv_link_session_receive(&b, &event, 6000u) ==
           LTV_LINK_SESSION_RX_REJECT_VERSION);
    event = rx_event(&ping, true);
    event.bytes[11] = 'X'; /* payload marker doesn't match PING */
    assert(ltv_link_session_receive(&b, &event, 7000u) ==
           LTV_LINK_SESSION_RX_REJECT_NONCE);
    event = rx_event(&ping, true);
    event.length = LTV_LINK_FRAME_MAX + 1u;
    assert(ltv_link_session_receive(&b, &event, 8000u) ==
           LTV_LINK_SESSION_RX_REJECT_LENGTH);
    assert(b.state == LTV_LINK_SESSION_ARMED && b.tx_attempts == 0u);

    /* A valid PING after rejected frames arms exactly one delayed response. */
    event = rx_event(&ping, true);
    assert(ltv_link_session_receive(&b, &event, 10000u) ==
           LTV_LINK_SESSION_RX_PING_ACCEPTED);
    assert(ltv_link_session_poll(&b, 110000u, NULL) ==
           LTV_LINK_SESSION_ACTION_NONE);
    ltv_link_packet_t pong = {0};
    assert(ltv_link_session_poll(&b, 110000u, &pong) ==
           LTV_LINK_SESSION_ACTION_SEND_PONG);
    assert(b.tx_attempts == 1u);
    assert(ltv_link_session_tx_failed(&b, false));
    assert(b.state == LTV_LINK_SESSION_ERROR && !b.authorization_armed);
    assert(ltv_link_session_poll(&b, 500000u, &pong) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(!ltv_link_session_arm(&b, 500000u, ARM_WINDOW_US));
}

static void test_initiator_timeout_nonce_and_abort(void)
{
    ltv_link_session_t a = {0};
    assert(ltv_link_session_init(&a, LTV_LINK_SESSION_INITIATOR, 1u, 2u));
    ltv_link_packet_t ping = {0}, pong = make_packet(LTV_LINK_TYPE_PONG, 2u,
                                                     1u, NONCE + 1u);
    const ltv_radio_event_t old_pong = rx_event(&pong, true);
    assert(ltv_link_session_receive(&a, &old_pong, 0u) ==
           LTV_LINK_SESSION_RX_REJECT_STATE);
    assert(ltv_link_session_start(&a, NONCE, &ping));
    assert(ltv_link_session_tx_done(&a, 100000u));
    assert(ltv_link_session_receive(&a, &old_pong, 200000u) ==
           LTV_LINK_SESSION_RX_REJECT_NONCE);
    pong = make_packet(LTV_LINK_TYPE_PONG, 3u, 1u, NONCE);
    ltv_radio_event_t event = rx_event(&pong, true);
    assert(ltv_link_session_receive(&a, &event, 210000u) ==
           LTV_LINK_SESSION_RX_REJECT_PEER);
    pong = make_packet(LTV_LINK_TYPE_PONG, 2u, 2u, NONCE);
    event = rx_event(&pong, true);
    assert(ltv_link_session_receive(&a, &event, 220000u) ==
           LTV_LINK_SESSION_RX_REJECT_SEQUENCE);
    pong = make_packet(LTV_LINK_TYPE_PING, 2u, 1u, NONCE);
    event = rx_event(&pong, true);
    assert(ltv_link_session_receive(&a, &event, 230000u) ==
           LTV_LINK_SESSION_RX_REJECT_TYPE);
    assert(ltv_link_session_poll(&a, 2100000u, &ping) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(a.state == LTV_LINK_SESSION_TIMEOUT && a.tx_attempts == 1u);
    assert(!ltv_link_session_start(&a, NONCE + 2u, &ping));

    ltv_link_session_t b = {0};
    assert(ltv_link_session_init(&b, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    assert(ltv_link_session_arm(&b, 0u, ARM_WINDOW_US));
    assert(ltv_link_session_abort(&b));
    assert(ltv_link_session_abort(&b)); /* idempotent */
    assert(b.state == LTV_LINK_SESSION_ABORTED && b.tx_attempts == 0u);
    assert(ltv_link_session_poll(&b, 10000000u, &ping) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(!ltv_link_session_arm(&b, 10000000u, ARM_WINDOW_US));

    ltv_link_session_t expiring = {0};
    assert(ltv_link_session_init(&expiring, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    assert(ltv_link_session_arm(&expiring, 0u, 1000u));
    assert(ltv_link_session_poll(&expiring, 1000u, &pong) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(expiring.state == LTV_LINK_SESSION_TIMEOUT && expiring.tx_attempts == 0u);
}

int main(void)
{
    test_success_and_duplicate();
    test_rejections_and_safety();
    test_initiator_timeout_nonce_and_abort();
    puts("PASS: bounded manual PING/PONG session, validation, timeout, abort and no-retry policy");
    return 0;
}
