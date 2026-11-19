#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "dtn_queue_persistence.h"
#include "dtn_queue_snapshot.h"
#include "link_packet.h"
#include "link_session.h"

typedef struct {
    uint8_t bytes[LTV_DTN_QUEUE_SNAPSHOT_MAX_SIZE];
    size_t length;
    bool present;
    unsigned fail_saves;
    unsigned saves;
} memory_store_t;

static ltv_dtn_storage_result_t load_store(void *context, uint8_t *bytes,
                                           size_t capacity, size_t *length)
{
    memory_store_t *store = context;
    if (!store->present) return LTV_DTN_STORAGE_NOT_FOUND;
    if (store->length > capacity) return LTV_DTN_STORAGE_BUFFER_TOO_SMALL;
    memcpy(bytes, store->bytes, store->length);
    *length = store->length;
    return LTV_DTN_STORAGE_OK;
}

static ltv_dtn_storage_result_t save_store(void *context, const uint8_t *bytes,
                                           size_t length)
{
    memory_store_t *store = context;
    ++store->saves;
    if (store->fail_saves > 0u) {
        --store->fail_saves;
        return LTV_DTN_STORAGE_IO_ERROR;
    }
    assert(length <= sizeof(store->bytes));
    memcpy(store->bytes, bytes, length);
    store->length = length;
    store->present = true;
    return LTV_DTN_STORAGE_OK;
}

static ltv_dtn_queue_storage_t io_for(memory_store_t *store)
{
    return (ltv_dtn_queue_storage_t){
        .context = store, .load = load_store, .save = save_store
    };
}

static void open_queue(ltv_dtn_queue_persistence_t *persistence,
                       ltv_dtn_queue_t *queue, memory_store_t *store,
                       uint16_t owner)
{
    const ltv_dtn_queue_storage_t io = io_for(store);
    bool loaded = false;
    size_t interrupted = 0u;
    assert(ltv_dtn_queue_persistence_open(persistence, queue, owner, 4u, &io,
                                         &loaded, &interrupted) ==
           LTV_DTN_PERSIST_OK);
}

static ltv_radio_event_t event_for(const ltv_link_packet_t *packet,
                                   bool crc_ok)
{
    ltv_radio_event_t event = {.kind = LTV_EVENT_RX, .crc_ok = crc_ok};
    assert(ltv_link_packet_encode(packet, event.bytes, sizeof(event.bytes),
                                  &event.length));
    return event;
}

static void test_persist_before_durable_ack_and_recovery(void)
{
    static const uint8_t content[] = "LTV2B2P:INBOX-ONE";
    memory_store_t sender_flash = {0};
    memory_store_t receiver_flash = {0};
    ltv_dtn_queue_persistence_t sender_store = {0}, receiver_store = {0};
    ltv_dtn_queue_t sender_queue = {0}, receiver_inbox = {0};
    open_queue(&sender_store, &sender_queue, &sender_flash, 1u);
    open_queue(&receiver_store, &receiver_inbox, &receiver_flash, 2u);

    ltv_dtn_message_id_t message_id = {0};
    assert(ltv_dtn_queue_persistence_enqueue(
               &sender_store, &sender_queue, 2u, content,
               sizeof(content) - 1u, &message_id) == LTV_DTN_PERSIST_OK);
    assert(message_id.origin_id == 1u && message_id.sequence == 1u);
    ltv_link_session_t sender = {0}, receiver = {0};
    assert(ltv_link_session_init_data_durable_ack(
        &sender, LTV_LINK_SESSION_INITIATOR, 1u, 2u));
    assert(ltv_link_session_init_data_durable_ack(
        &receiver, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    ltv_link_packet_t data = {0}, ack = {0};
    assert(ltv_link_session_start_data_durable_ack(
        &sender, 2u, message_id.sequence, content, sizeof(content) - 1u,
        &data));
    assert(ltv_dtn_queue_persistence_mark_in_flight(
               &sender_store, &sender_queue, message_id) == LTV_DTN_PERSIST_OK);
    assert(ltv_link_session_arm(&receiver, 100u, 180000000u));
    assert(ltv_link_session_tx_done(&sender, 200u));

    ltv_radio_event_t event = event_for(&data, true);
    assert(ltv_link_session_receive(&receiver, &event, 300u) ==
           LTV_LINK_SESSION_RX_DATA_ACCEPTED);
    assert(receiver.state == LTV_LINK_SESSION_WAIT_STORAGE);
    assert(ltv_link_session_poll(&receiver, 100000u, &ack) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(receiver.tx_attempts == 0u);

    assert(ltv_dtn_queue_persistence_import_received(
               &receiver_store, &receiver_inbox, message_id, 2u, content,
               sizeof(content) - 1u) == LTV_DTN_PERSIST_OK);
    assert(receiver_flash.present && receiver_flash.saves == 1u);
    assert(ltv_link_session_storage_complete(&receiver, true, 500000u));
    assert(ltv_link_session_poll(&receiver, 599999u, &ack) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(ltv_link_session_poll(&receiver, 600000u, &ack) ==
           LTV_LINK_SESSION_ACTION_SEND_DURABLE_ACK);
    assert(ack.type == LTV_LINK_TYPE_ACK_DURABLE && ack.sender_id == 2u &&
           ack.sequence == message_id.sequence);
    uint16_t ack_origin = 0u;
    assert(ltv_link_ack_payload_decode(ack.payload, ack.payload_len,
                                       &ack_origin));
    assert(ack_origin == 1u && receiver.tx_attempts == 1u);
    assert(ltv_link_session_tx_done(&receiver, 601000u));

    event = event_for(&ack, true);
    assert(ltv_link_session_receive(&sender, &event, 602000u) ==
           LTV_LINK_SESSION_RX_DURABLE_ACK_ACCEPTED);
    assert(ltv_dtn_queue_persistence_mark_acked_durable(
               &sender_store, &sender_queue, message_id) == LTV_DTN_PERSIST_OK);
    ltv_dtn_message_t saved = {0};
    assert(ltv_dtn_queue_get(&sender_queue, message_id, &saved) ==
           LTV_DTN_QUEUE_OK);
    assert(saved.state == LTV_DTN_MESSAGE_ACKED_DURABLE &&
           sender_queue.count == 1u);

    ltv_dtn_queue_persistence_t rebooted_store = {0};
    ltv_dtn_queue_t rebooted_inbox = {0};
    open_queue(&rebooted_store, &rebooted_inbox, &receiver_flash, 2u);
    assert(rebooted_inbox.count == 1u);
    assert(ltv_dtn_queue_get(&rebooted_inbox, message_id, &saved) ==
           LTV_DTN_QUEUE_OK);
    assert(saved.state == LTV_DTN_MESSAGE_STORED_DURABLE &&
           saved.destination_id == 2u &&
           saved.content_len == sizeof(content) - 1u &&
           memcmp(saved.content, content, saved.content_len) == 0);
    const unsigned writes_before_duplicate = receiver_flash.saves;
    assert(ltv_dtn_queue_persistence_import_received(
               &rebooted_store, &rebooted_inbox, message_id, 2u, content,
               sizeof(content) - 1u) == LTV_DTN_PERSIST_DUPLICATE);
    assert(rebooted_inbox.count == 1u &&
           receiver_flash.saves == writes_before_duplicate);
    static const uint8_t changed[] = "different-content";
    assert(ltv_dtn_queue_persistence_import_received(
               &rebooted_store, &rebooted_inbox, message_id, 2u, changed,
               sizeof(changed) - 1u) == LTV_DTN_PERSIST_ID_CONFLICT);
    puts("PASS: DATA persists before ACK_DURABLE; sender retains copy; inbox recovery and deduplication");
}

static void test_storage_failure_never_produces_positive_ack(void)
{
    static const uint8_t content[] = "must-not-ack";
    memory_store_t receiver_flash = {.fail_saves = 1u};
    ltv_dtn_queue_persistence_t receiver_store = {0};
    ltv_dtn_queue_t receiver_inbox = {0};
    open_queue(&receiver_store, &receiver_inbox, &receiver_flash, 2u);

    ltv_link_session_t receiver = {0};
    assert(ltv_link_session_init_data_durable_ack(
        &receiver, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    assert(ltv_link_session_arm(&receiver, 0u, 180000000u));
    const ltv_link_packet_t data = {
        .type = LTV_LINK_TYPE_DATA, .sender_id = 1u, .sequence = 5u,
        .payload_len = (uint8_t)(2u + sizeof(content) - 1u),
        .payload = {0u, 2u, 'm','u','s','t','-','n','o','t','-','a','c','k'}
    };
    const ltv_radio_event_t event = event_for(&data, true);
    assert(ltv_link_session_receive(&receiver, &event, 100u) ==
           LTV_LINK_SESSION_RX_DATA_ACCEPTED);
    assert(ltv_dtn_queue_persistence_import_received(
               &receiver_store, &receiver_inbox,
               (ltv_dtn_message_id_t){.origin_id = 1u, .sequence = 5u},
               2u, content, sizeof(content) - 1u) ==
           LTV_DTN_PERSIST_STORAGE_ERROR);
    assert(receiver_inbox.count == 0u && !receiver_store.ready);
    assert(ltv_link_session_storage_complete(&receiver, false, 200u));
    ltv_link_packet_t reply = {0};
    assert(receiver.state == LTV_LINK_SESSION_ERROR);
    assert(ltv_link_session_poll(&receiver, 500000u, &reply) ==
           LTV_LINK_SESSION_ACTION_NONE);
    assert(receiver.tx_attempts == 0u);

    ltv_link_session_t unarmed = {0};
    assert(ltv_link_session_init_data_durable_ack(
        &unarmed, LTV_LINK_SESSION_RESPONDER, 2u, 1u));
    assert(ltv_link_session_receive(&unarmed, &event, 300u) ==
           LTV_LINK_SESSION_RX_REJECT_STATE);
    assert(ltv_link_session_poll(&unarmed, 500000u, &reply) ==
           LTV_LINK_SESSION_ACTION_NONE);
    puts("PASS: NVS failure and missing ARM suppress ACK_DURABLE and all RF attempts");
}

static void test_durable_ack_rejects_volatile_and_wrong_identity(void)
{
    static const uint8_t content[] = "correlated";
    ltv_link_session_t sender = {0};
    assert(ltv_link_session_init_data_durable_ack(
        &sender, LTV_LINK_SESSION_INITIATOR, 1u, 2u));
    ltv_link_packet_t data = {0};
    assert(ltv_link_session_start_data_durable_ack(
        &sender, 2u, 7u, content, sizeof(content) - 1u, &data));
    assert(ltv_link_session_tx_done(&sender, 100u));

    ltv_link_packet_t ack = {
        .type = LTV_LINK_TYPE_ACK, .sender_id = 2u, .sequence = 7u,
        .payload_len = 2u, .payload = {0u, 1u}
    };
    ltv_radio_event_t event = event_for(&ack, true);
    assert(ltv_link_session_receive(&sender, &event, 200u) ==
           LTV_LINK_SESSION_RX_REJECT_TYPE);
    ack.type = LTV_LINK_TYPE_ACK_DURABLE;
    ack.sender_id = 9u;
    event = event_for(&ack, true);
    assert(ltv_link_session_receive(&sender, &event, 300u) ==
           LTV_LINK_SESSION_RX_REJECT_PEER);
    ack.sender_id = 2u;
    ack.sequence = 8u;
    event = event_for(&ack, true);
    assert(ltv_link_session_receive(&sender, &event, 400u) ==
           LTV_LINK_SESSION_RX_REJECT_SEQUENCE);
    ack.sequence = 7u;
    ack.payload[1] = 8u;
    event = event_for(&ack, true);
    assert(ltv_link_session_receive(&sender, &event, 500u) ==
           LTV_LINK_SESSION_RX_REJECT_MESSAGE_ID);
    ack.payload[1] = 1u;
    event = event_for(&ack, false);
    assert(ltv_link_session_receive(&sender, &event, 600u) ==
           LTV_LINK_SESSION_RX_REJECT_CRC);
    event = event_for(&ack, true);
    assert(ltv_link_session_receive(&sender, &event, 700u) ==
           LTV_LINK_SESSION_RX_DURABLE_ACK_ACCEPTED);
    assert(ltv_link_session_receive(&sender, &event, 800u) ==
           LTV_LINK_SESSION_RX_DUPLICATE);
    puts("PASS: ACK_DURABLE requires active session, peer, CRC, origin and exact sequence");
}

int main(void)
{
    test_persist_before_durable_ack_and_recovery();
    test_storage_failure_never_produces_positive_ack();
    test_durable_ack_rejects_volatile_and_wrong_identity();
    return 0;
}
