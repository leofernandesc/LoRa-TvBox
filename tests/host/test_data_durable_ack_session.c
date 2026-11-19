#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "link_packet.h"
#include "link_session.h"

#define ARM_TIMEOUT_US 180000000u

static ltv_radio_event_t event_for(const ltv_link_packet_t *packet,
                                   bool crc_ok)
{
    ltv_radio_event_t event = {.kind = LTV_EVENT_RX, .crc_ok = crc_ok};
    assert(ltv_link_packet_encode(packet, event.bytes, sizeof(event.bytes),
                                  &event.length));
    return event;
}

static ltv_link_packet_t make_data(uint16_t sender, uint16_t destination,
                                   uint32_t sequence)
{
    static const uint8_t content[] = "durable-stage-data";
    ltv_link_packet_t data = {
        .type = LTV_LINK_TYPE_DATA,
        .sender_id = sender,
        .sequence = sequence
    };
    assert(ltv_link_data_payload_encode(destination, content,
                                        sizeof(content) - 1u,
                                        data.payload, sizeof(data.payload),
                                        &data.payload_len));
    return data;
}

static ltv_link_packet_t make_durable_ack(uint16_t sender, uint16_t origin,
                                          uint32_t sequence)
{
    ltv_link_packet_t ack = {
        .type = LTV_LINK_TYPE_ACK_DURABLE,
        .sender_id = sender,
        .sequence = sequence,
        .payload_len = LTV_LINK_ACK_PAYLOAD_BYTES
    };
    assert(ltv_link_ack_payload_encode(origin, ack.payload));
    return ack;
}

static void test_b_requires_arm_and_persisted_result_before_ack(void)
{
    ltv_link_session_t b = {0};
    assert(ltv_link_session_init_data_durable_ack(
        &b, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    const ltv_link_packet_t data = make_data(1u, 2u, 11u);
    ltv_radio_event_t event = event_for(&data, true);
    ltv_link_packet_t response = {0};
    assert(ltv_link_session_receive(&b, &event, 100u) ==
           LTV_LINK_SESSION_RX_REJECT_STATE);
    assert(ltv_link_session_poll(&b, 1000000u, &response) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(b.tx_attempts == 0u);

    assert(ltv_link_session_arm(&b, 200u, ARM_TIMEOUT_US));
    event = event_for(&data, false);
    assert(ltv_link_session_receive(&b, &event, 300u) ==
           LTV_LINK_SESSION_RX_REJECT_CRC);
    event = event_for(&data, true);
    assert(ltv_link_session_receive(&b, &event, 400u) ==
           LTV_LINK_SESSION_RX_DATA_ACCEPTED);
    assert(b.state == LTV_LINK_SESSION_WAIT_STORAGE &&
           b.authorization_armed && b.tx_attempts == 0u);
    assert(ltv_link_session_poll(&b, 200000u, &response) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(ltv_link_session_storage_complete(&b, false, 500u));
    assert(b.state == LTV_LINK_SESSION_ERROR &&
           !b.authorization_armed && b.tx_attempts == 0u);
    assert(ltv_link_session_poll(&b, 400000u, &response) ==
           LTV_LINK_SESSION_ACTION_NONE);
    puts("PASS: NODE_B requires manual ARM and confirmed persistence before any durable ACK");
}

static void test_one_durable_ack_and_duplicate_suppression(void)
{
    ltv_link_session_t b = {0};
    assert(ltv_link_session_init_data_durable_ack(
        &b, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    const ltv_link_packet_t data = make_data(1u, 2u, 12u);
    ltv_radio_event_t event = event_for(&data, true);
    assert(ltv_link_session_arm(&b, 1000u, ARM_TIMEOUT_US));
    assert(ltv_link_session_receive(&b, &event, 2000u) ==
           LTV_LINK_SESSION_RX_DATA_ACCEPTED);
    assert(ltv_link_session_receive(&b, &event, 3000u) ==
           LTV_LINK_SESSION_RX_DUPLICATE);
    assert(b.duplicate_rx == 1u && b.tx_attempts == 0u);
    assert(ltv_link_session_storage_complete(&b, true, 5000u));
    ltv_link_packet_t ack = {0};
    assert(ltv_link_session_poll(&b, 104999u, &ack) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(ltv_link_session_poll(&b, 105000u, &ack) ==
           LTV_LINK_SESSION_ACTION_SEND_DURABLE_ACK);
    assert(ack.type == LTV_LINK_TYPE_ACK_DURABLE && ack.sender_id == 2u &&
           ack.sequence == 12u && !b.authorization_armed &&
           b.tx_attempts == 1u);
    assert(ltv_link_session_receive(&b, &event, 106000u) ==
           LTV_LINK_SESSION_RX_DUPLICATE);
    assert(ltv_link_session_poll(&b, 300000u, &ack) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(b.tx_attempts == 1u);
    assert(ltv_link_session_tx_done(&b, 310000u));
    assert(b.state == LTV_LINK_SESSION_COMPLETE);
    puts("PASS: one committed DATA yields at most one manually authorized ACK_DURABLE");
}

static void test_sender_requires_correlated_durable_ack_only(void)
{
    static const uint8_t content[] = "sender-data";
    ltv_link_session_t a = {0};
    assert(ltv_link_session_init_data_durable_ack(
        &a, LTV_LINK_SESSION_INITIATOR, 1u, 2u));
    ltv_link_packet_t data = {0};
    assert(ltv_link_session_start_data_durable_ack(
        &a, 2u, 13u, content, sizeof(content) - 1u, &data));
    assert(ltv_link_session_tx_done(&a, 100u));

    ltv_radio_event_t event = {0};
    ltv_link_packet_t reply = {
        .type = LTV_LINK_TYPE_ACK,
        .sender_id = 2u,
        .sequence = 13u,
        .payload_len = LTV_LINK_ACK_PAYLOAD_BYTES,
        .payload = {0u, 1u}
    };
    event = event_for(&reply, true);
    assert(ltv_link_session_receive(&a, &event, 200u) ==
           LTV_LINK_SESSION_RX_REJECT_TYPE);
    reply = make_durable_ack(9u, 1u, 13u);
    event = event_for(&reply, true);
    assert(ltv_link_session_receive(&a, &event, 300u) ==
           LTV_LINK_SESSION_RX_REJECT_PEER);
    reply = make_durable_ack(2u, 9u, 13u);
    event = event_for(&reply, true);
    assert(ltv_link_session_receive(&a, &event, 400u) ==
           LTV_LINK_SESSION_RX_REJECT_MESSAGE_ID);
    reply = make_durable_ack(2u, 1u, 14u);
    event = event_for(&reply, true);
    assert(ltv_link_session_receive(&a, &event, 500u) ==
           LTV_LINK_SESSION_RX_REJECT_SEQUENCE);
    reply = make_durable_ack(2u, 1u, 13u);
    event = event_for(&reply, false);
    assert(ltv_link_session_receive(&a, &event, 600u) ==
           LTV_LINK_SESSION_RX_REJECT_CRC);
    event = event_for(&reply, true);
    assert(ltv_link_session_receive(&a, &event, 700u) ==
           LTV_LINK_SESSION_RX_DURABLE_ACK_ACCEPTED);
    assert(a.state == LTV_LINK_SESSION_COMPLETE &&
           a.accepted_rx == 1u && a.tx_attempts == 1u);
    assert(ltv_link_session_receive(&a, &event, 800u) ==
           LTV_LINK_SESSION_RX_DUPLICATE);
    puts("PASS: sender accepts only matching ACK_DURABLE for its active DATA session");
}

static void test_timeout_abort_and_storage_deadline_are_terminal(void)
{
    static const uint8_t content[] = "timeout";
    ltv_link_session_t a = {0};
    assert(ltv_link_session_init_data_durable_ack(
        &a, LTV_LINK_SESSION_INITIATOR, 1u, 2u));
    ltv_link_packet_t data = {0}, reply = {0};
    assert(ltv_link_session_start_data_durable_ack(
        &a, 2u, 1u, content, sizeof(content) - 1u, &data));
    assert(ltv_link_session_tx_done(&a, 100u));
    assert(ltv_link_session_poll(&a, 100u + LTV_LINK_SESSION_ACK_TIMEOUT_US,
                                 &reply) == LTV_LINK_SESSION_ACTION_NONE);
    assert(a.state == LTV_LINK_SESSION_TIMEOUT && a.tx_attempts == 1u);

    ltv_link_session_t b = {0};
    assert(ltv_link_session_init_data_durable_ack(
        &b, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    const ltv_link_packet_t incoming = make_data(1u, 2u, 2u);
    ltv_radio_event_t event = event_for(&incoming, true);
    assert(ltv_link_session_arm(&b, 0u, ARM_TIMEOUT_US));
    assert(ltv_link_session_receive(&b, &event, 1u) ==
           LTV_LINK_SESSION_RX_DATA_ACCEPTED);
    assert(ltv_link_session_poll(&b, 1u + 2000000u, &reply) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(b.state == LTV_LINK_SESSION_TIMEOUT && b.tx_attempts == 0u);

    ltv_link_session_t late_storage = {0};
    assert(ltv_link_session_init_data_durable_ack(
        &late_storage, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    assert(ltv_link_session_arm(&late_storage, 0u, ARM_TIMEOUT_US));
    assert(ltv_link_session_receive(&late_storage, &event, 1u) ==
           LTV_LINK_SESSION_RX_DATA_ACCEPTED);
    assert(!ltv_link_session_storage_complete(
        &late_storage, true, 1u + 2000000u));
    assert(late_storage.state == LTV_LINK_SESSION_TIMEOUT &&
           !late_storage.authorization_armed && late_storage.tx_attempts == 0u);
    assert(ltv_link_session_poll(&late_storage, 3000000u, &reply) ==
           LTV_LINK_SESSION_ACTION_NONE);

    ltv_link_session_t aborted = {0};
    assert(ltv_link_session_init_data_durable_ack(
        &aborted, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    assert(ltv_link_session_arm(&aborted, 0u, ARM_TIMEOUT_US));
    assert(ltv_link_session_abort(&aborted));
    assert(ltv_link_session_abort(&aborted));
    assert(aborted.state == LTV_LINK_SESSION_ABORTED &&
           !aborted.authorization_armed && aborted.tx_attempts == 0u);
    puts("PASS: durable-session timeout, storage deadline and abort are terminal with no retry");
}

int main(void)
{
    test_b_requires_arm_and_persisted_result_before_ack();
    test_one_durable_ack_and_duplicate_suppression();
    test_sender_requires_correlated_durable_ack_only();
    test_timeout_abort_and_storage_deadline_are_terminal();
    return 0;
}
