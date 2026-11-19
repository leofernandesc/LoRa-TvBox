#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "dtn_queue.h"

static void test_capacity_identity_content_and_fifo_selection(void)
{
    ltv_dtn_queue_t queue = {0};
    assert(ltv_dtn_queue_init(&queue, 1u, 2u) == LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_count(&queue) == 0u);
    assert(ltv_dtn_queue_capacity(&queue) == 2u);
    assert(ltv_dtn_queue_init(&queue, 1u, 0u) == LTV_DTN_QUEUE_INVALID);
    assert(ltv_dtn_queue_init(&queue, 1u, LTV_DTN_QUEUE_MAX_CAPACITY + 1u) ==
           LTV_DTN_QUEUE_INVALID);

    static const uint8_t first[] = "first-local-message";
    static const uint8_t second[] = "second-local-message";
    ltv_dtn_message_id_t id1 = {0}, id2 = {0}, rejected = {0};
    assert(ltv_dtn_queue_enqueue(&queue, 2u, first, sizeof(first) - 1u, &id1) ==
           LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_enqueue(&queue, 2u, second, sizeof(second) - 1u, &id2) ==
           LTV_DTN_QUEUE_OK);
    assert(id1.origin_id == 1u && id1.sequence == 1u);
    assert(id2.origin_id == 1u && id2.sequence == 2u);
    assert(!ltv_dtn_message_id_equal(id1, id2));

    assert(ltv_dtn_queue_enqueue(&queue, 2u, first, sizeof(first) - 1u,
                                 &rejected) == LTV_DTN_QUEUE_FULL);
    assert(rejected.origin_id == 0u && rejected.sequence == 0u);
    assert(queue.count == 2u && queue.next_sequence == 3u);
    assert(ltv_dtn_queue_count(&queue) == 2u);

    ltv_dtn_message_t selected = {0}, fetched = {0};
    assert(ltv_dtn_queue_select_pending(&queue, &selected) == LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_message_id_equal(selected.id, id1));
    assert(selected.state == LTV_DTN_MESSAGE_PENDING);
    assert(ltv_dtn_queue_get(&queue, id2, &fetched) == LTV_DTN_QUEUE_OK);
    assert(fetched.destination_id == 2u && fetched.content_len == sizeof(second) - 1u);
    assert(memcmp(fetched.content, second, fetched.content_len) == 0);
    assert(ltv_dtn_queue_get_at(&queue, 0u, &fetched) == LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_message_id_equal(fetched.id, id1));
    assert(ltv_dtn_queue_get_at(&queue, 2u, &fetched) == LTV_DTN_QUEUE_NOT_FOUND);
    puts("PASS: bounded queue capacity, deterministic full result, IDs, contents and pending selection");
}

static void test_states_failure_retention_and_explicit_removal(void)
{
    ltv_dtn_queue_t queue = {0};
    assert(ltv_dtn_queue_init(&queue, 1u, 2u) == LTV_DTN_QUEUE_OK);
    static const uint8_t content[] = "volatile-ack-demo";
    ltv_dtn_message_id_t acked_id = {0}, failed_id = {0}, next_id = {0};
    assert(ltv_dtn_queue_enqueue(&queue, 2u, content, sizeof(content) - 1u,
                                 &acked_id) == LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_enqueue(&queue, 2u, content, sizeof(content) - 1u,
                                 &failed_id) == LTV_DTN_QUEUE_OK);

    assert(ltv_dtn_queue_mark_acked_volatile(&queue, acked_id) ==
           LTV_DTN_QUEUE_BAD_STATE);
    assert(ltv_dtn_queue_remove(&queue, acked_id) == LTV_DTN_QUEUE_BAD_STATE);
    assert(ltv_dtn_queue_mark_in_flight(&queue, acked_id) == LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_mark_in_flight(&queue, acked_id) == LTV_DTN_QUEUE_BAD_STATE);
    assert(ltv_dtn_queue_mark_acked_volatile(&queue, acked_id) == LTV_DTN_QUEUE_OK);

    ltv_dtn_message_t fetched = {0};
    assert(queue.count == 2u); /* ACK never deletes the only volatile copy. */
    assert(ltv_dtn_queue_get(&queue, acked_id, &fetched) == LTV_DTN_QUEUE_OK);
    assert(fetched.state == LTV_DTN_MESSAGE_ACKED_VOLATILE);
    assert(fetched.content_len == sizeof(content) - 1u);
    assert(memcmp(fetched.content, content, fetched.content_len) == 0);
    assert(ltv_dtn_queue_mark_failed(&queue, acked_id) == LTV_DTN_QUEUE_BAD_STATE);

    assert(ltv_dtn_queue_mark_in_flight(&queue, failed_id) == LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_mark_failed(&queue, failed_id) == LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_get(&queue, failed_id, &fetched) == LTV_DTN_QUEUE_OK);
    assert(fetched.state == LTV_DTN_MESSAGE_FAILED);
    assert(memcmp(fetched.content, content, fetched.content_len) == 0);
    assert(ltv_dtn_queue_select_pending(&queue, &fetched) == LTV_DTN_QUEUE_NOT_FOUND);

    assert(ltv_dtn_queue_remove(&queue, acked_id) == LTV_DTN_QUEUE_OK);
    assert(queue.count == 1u);
    assert(ltv_dtn_queue_remove(&queue, failed_id) == LTV_DTN_QUEUE_OK);
    assert(queue.count == 0u);
    assert(ltv_dtn_queue_enqueue(&queue, 2u, content, sizeof(content) - 1u,
                                 &next_id) == LTV_DTN_QUEUE_OK);
    assert(next_id.sequence == 3u); /* Explicit removal does not recycle IDs. */
    puts("PASS: ACKED_VOLATILE and FAILED transitions retain payload until explicit removal");
}

static void test_invalid_input_and_sequence_exhaustion(void)
{
    ltv_dtn_queue_t queue = {0};
    assert(ltv_dtn_queue_init(&queue, 1u, 1u) == LTV_DTN_QUEUE_OK);
    static const uint8_t content[] = "x";
    ltv_dtn_message_id_t id = {0};
    assert(ltv_dtn_queue_enqueue(&queue, 0u, content, sizeof(content) - 1u,
                                 &id) == LTV_DTN_QUEUE_INVALID);
    assert(ltv_dtn_queue_enqueue(&queue, 1u, content, sizeof(content) - 1u,
                                 &id) == LTV_DTN_QUEUE_INVALID);
    assert(ltv_dtn_queue_enqueue(&queue, 2u, NULL, 1u, &id) == LTV_DTN_QUEUE_INVALID);
    assert(ltv_dtn_queue_enqueue(&queue, 2u, content, 0u, &id) == LTV_DTN_QUEUE_INVALID);
    uint8_t oversized[LTV_LINK_DATA_CONTENT_MAX + 1u] = {0};
    assert(ltv_dtn_queue_enqueue(&queue, 2u, oversized, sizeof(oversized), &id) ==
           LTV_DTN_QUEUE_INVALID);
    assert(queue.count == 0u && queue.next_sequence == 1u);

    queue.next_sequence = UINT32_MAX;
    assert(ltv_dtn_queue_enqueue(&queue, 2u, content, sizeof(content) - 1u,
                                 &id) == LTV_DTN_QUEUE_OK);
    assert(id.sequence == UINT32_MAX);
    assert(ltv_dtn_queue_remove(&queue, id) == LTV_DTN_QUEUE_BAD_STATE);
    assert(ltv_dtn_queue_mark_in_flight(&queue, id) == LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_mark_failed(&queue, id) == LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_remove(&queue, id) == LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_enqueue(&queue, 2u, content, sizeof(content) - 1u,
                                 &id) == LTV_DTN_QUEUE_SEQUENCE_EXHAUSTED);
    puts("PASS: invalid message bounds and non-wrapping per-lifetime sequence IDs");
}

static void test_persistent_import_deduplicates_and_durable_ack_retains_sender_copy(void)
{
    static const uint8_t received[] = "durable-record";
    ltv_dtn_queue_t inbox = {0};
    assert(ltv_dtn_queue_init(&inbox, 2u, 1u) == LTV_DTN_QUEUE_OK);
    const ltv_dtn_message_id_t remote_id = {.origin_id = 1u, .sequence = 9u};
    assert(ltv_dtn_queue_import_received(
               &inbox, remote_id, 2u, received, sizeof(received) - 1u) ==
           LTV_DTN_QUEUE_OK);
    ltv_dtn_message_t stored = {0};
    assert(ltv_dtn_queue_get(&inbox, remote_id, &stored) == LTV_DTN_QUEUE_OK);
    assert(stored.state == LTV_DTN_MESSAGE_STORED_DURABLE);
    assert(stored.destination_id == 2u &&
           stored.content_len == sizeof(received) - 1u &&
           memcmp(stored.content, received, stored.content_len) == 0);
    assert(ltv_dtn_queue_import_received(
               &inbox, remote_id, 2u, received, sizeof(received) - 1u) ==
           LTV_DTN_QUEUE_DUPLICATE);
    static const uint8_t conflict[] = "different";
    assert(ltv_dtn_queue_import_received(
               &inbox, remote_id, 2u, conflict, sizeof(conflict) - 1u) ==
           LTV_DTN_QUEUE_ID_CONFLICT);
    assert(ltv_dtn_queue_count(&inbox) == 1u);
    assert(ltv_dtn_queue_remove(&inbox, remote_id) == LTV_DTN_QUEUE_BAD_STATE);

    ltv_dtn_queue_t sender = {0};
    assert(ltv_dtn_queue_init(&sender, 1u, 1u) == LTV_DTN_QUEUE_OK);
    ltv_dtn_message_id_t local_id = {0};
    assert(ltv_dtn_queue_enqueue(&sender, 2u, received,
                                 sizeof(received) - 1u, &local_id) ==
           LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_mark_in_flight(&sender, local_id) == LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_mark_acked_durable(&sender, local_id) ==
           LTV_DTN_QUEUE_OK);
    assert(ltv_dtn_queue_get(&sender, local_id, &stored) == LTV_DTN_QUEUE_OK);
    assert(stored.state == LTV_DTN_MESSAGE_ACKED_DURABLE &&
           sender.count == 1u);
    assert(ltv_dtn_queue_remove(&sender, local_id) == LTV_DTN_QUEUE_OK);
    puts("PASS: durable inbox import/deduplication and explicit sender-copy removal");
}

int main(void)
{
    test_capacity_identity_content_and_fifo_selection();
    test_states_failure_retention_and_explicit_removal();
    test_invalid_input_and_sequence_exhaustion();
    test_persistent_import_deduplicates_and_durable_ack_retains_sender_copy();
    return 0;
}
