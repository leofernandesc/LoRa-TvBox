#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "dtn_queue.h"
#include "link_packet.h"
#include "link_session.h"

static ltv_radio_event_t encode_rx(const ltv_link_packet_t *packet)
{
    ltv_radio_event_t event = {.kind = LTV_EVENT_RX, .crc_ok = true};
    assert(ltv_link_packet_encode(packet, event.bytes, sizeof(event.bytes),
                                  &event.length));
    return event;
}

static void test_queue_selected_data_and_correlated_ack(void)
{
    static const uint8_t content1[] = "queued-message-one";
    static const uint8_t content2[] = "queued-message-two";
    ltv_dtn_queue_t queue = {0};
    assert(ltv_dtn_queue_init(&queue, 1u, 3u) == LTV_DTN_QUEUE_OK);
    ltv_dtn_message_id_t id1 = {0}, id2 = {0};
    assert(ltv_dtn_queue_enqueue(&queue, 2u, content1, sizeof(content1) - 1u,
                                 &id1) == LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_enqueue(&queue, 2u, content2, sizeof(content2) - 1u,
                                 &id2) == LTV_DTN_QUEUE_OK);

    ltv_dtn_message_t selected = {0};
    assert(ltv_dtn_queue_get(&queue, id2, &selected) == LTV_DTN_QUEUE_OK);
    assert(selected.state == LTV_DTN_MESSAGE_PENDING);
    ltv_link_session_t a = {0}, b = {0};
    assert(ltv_link_session_init_data_ack(&a, LTV_LINK_SESSION_INITIATOR, 1u, 2u));
    assert(ltv_link_session_init_data_ack(&b, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    ltv_link_packet_t data = {0}, ack = {0};
    assert(ltv_link_session_start_data_ack(&a, selected.destination_id,
                                           selected.id.sequence,
                                           selected.content, selected.content_len,
                                           &data));
    assert(ltv_dtn_queue_mark_in_flight(&queue, selected.id) == LTV_DTN_QUEUE_OK);
    assert(ltv_link_session_tx_done(&a, 1000u));

    assert(ltv_link_session_arm(&b, 1000u, 180000000u));
    ltv_radio_event_t event = encode_rx(&data);
    assert(ltv_link_session_receive(&b, &event, 2000u) ==
           LTV_LINK_SESSION_RX_DATA_ACCEPTED);
    assert(ltv_link_session_poll(&b, 102000u, &ack) ==
           LTV_LINK_SESSION_ACTION_SEND_ACK);
    assert(ltv_link_session_tx_done(&b, 103000u));

    event = encode_rx(&ack);
    assert(ltv_link_session_receive(&a, &event, 104000u) ==
           LTV_LINK_SESSION_RX_ACK_ACCEPTED);
    assert(ltv_dtn_queue_mark_acked_volatile(&queue, selected.id) ==
           LTV_DTN_QUEUE_OK);
    assert(queue.count == 2u);
    assert(ltv_dtn_queue_get(&queue, id2, &selected) == LTV_DTN_QUEUE_OK);
    assert(selected.state == LTV_DTN_MESSAGE_ACKED_VOLATILE);
    assert(selected.id.sequence == 2u && selected.destination_id == 2u);
    assert(memcmp(selected.content, content2, sizeof(content2) - 1u) == 0);
    assert(ltv_dtn_queue_get(&queue, id1, &selected) == LTV_DTN_QUEUE_OK);
    assert(selected.state == LTV_DTN_MESSAGE_PENDING);
    puts("PASS: selected queue item traverses DATA/ACK codec and FSM; matching ACK leaves a retained volatile copy");
}

static void test_failed_ack_keeps_payload_and_no_automatic_send(void)
{
    static const uint8_t content[] = "keep-on-timeout";
    ltv_dtn_queue_t queue = {0};
    assert(ltv_dtn_queue_init(&queue, 1u, 2u) == LTV_DTN_QUEUE_OK);
    ltv_dtn_message_id_t id = {0};
    assert(ltv_dtn_queue_enqueue(&queue, 2u, content, sizeof(content) - 1u,
                                 &id) == LTV_DTN_QUEUE_OK);
    ltv_dtn_message_t selected = {0};
    assert(ltv_dtn_queue_select_pending(&queue, &selected) == LTV_DTN_QUEUE_OK);
    assert(selected.state == LTV_DTN_MESSAGE_PENDING); /* selecting does not send */

    ltv_link_session_t session = {0};
    ltv_link_packet_t data = {0}, unused_ack = {0};
    assert(ltv_link_session_init_data_ack(&session, LTV_LINK_SESSION_INITIATOR,
                                         1u, 2u));
    assert(ltv_link_session_start_data_ack(&session, 2u, id.sequence,
                                           content, sizeof(content) - 1u, &data));
    assert(ltv_dtn_queue_mark_in_flight(&queue, id) == LTV_DTN_QUEUE_OK);
    assert(ltv_link_session_tx_done(&session, 1000u));
    assert(ltv_link_session_poll(&session, 2001000u, &unused_ack) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(session.state == LTV_LINK_SESSION_TIMEOUT);
    assert(ltv_dtn_queue_mark_failed(&queue, id) == LTV_DTN_QUEUE_OK);
    assert(ltv_link_session_start_data_ack(&session, 2u, id.sequence + 1u,
                                           content, sizeof(content) - 1u, &data) ==
           false); /* terminal timeout cannot retry in this session */

    assert(queue.count == 1u);
    assert(ltv_dtn_queue_get(&queue, id, &selected) == LTV_DTN_QUEUE_OK);
    assert(selected.state == LTV_DTN_MESSAGE_FAILED);
    assert(selected.content_len == sizeof(content) - 1u);
    assert(memcmp(selected.content, content, selected.content_len) == 0);
    puts("PASS: selection alone does not send; ACK timeout marks FAILED and retains the only queued copy");
}

int main(void)
{
    test_queue_selected_data_and_correlated_ack();
    test_failed_ack_keeps_payload_and_no_automatic_send();
    return 0;
}
