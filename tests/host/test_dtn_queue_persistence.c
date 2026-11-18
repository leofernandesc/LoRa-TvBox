#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "dtn_queue_persistence.h"
#include "dtn_queue_snapshot.h"

typedef struct {
    uint8_t bytes[LTV_DTN_QUEUE_SNAPSHOT_MAX_SIZE];
    size_t length;
    bool present;
    bool fail_load;
    unsigned fail_saves;
    unsigned save_calls;
} memory_store_t;

static ltv_dtn_storage_result_t memory_load(void *context, uint8_t *buffer,
                                            size_t capacity, size_t *length)
{
    memory_store_t *memory = context;
    if (memory->fail_load) return LTV_DTN_STORAGE_IO_ERROR;
    if (!memory->present) return LTV_DTN_STORAGE_NOT_FOUND;
    if (memory->length > capacity) return LTV_DTN_STORAGE_BUFFER_TOO_SMALL;
    memcpy(buffer, memory->bytes, memory->length);
    *length = memory->length;
    return LTV_DTN_STORAGE_OK;
}

static ltv_dtn_storage_result_t memory_save(void *context,
                                            const uint8_t *buffer,
                                            size_t length)
{
    memory_store_t *memory = context;
    ++memory->save_calls;
    if (memory->fail_saves > 0u) {
        --memory->fail_saves;
        return LTV_DTN_STORAGE_IO_ERROR;
    }
    assert(length <= sizeof(memory->bytes));
    memcpy(memory->bytes, buffer, length);
    memory->length = length;
    memory->present = true;
    return LTV_DTN_STORAGE_OK;
}

static ltv_dtn_queue_storage_t backend(memory_store_t *memory)
{
    return (ltv_dtn_queue_storage_t){
        .context = memory,
        .load = memory_load,
        .save = memory_save
    };
}

static void open_store(ltv_dtn_queue_persistence_t *persistence,
                       ltv_dtn_queue_t *queue, memory_store_t *memory,
                       bool *loaded, size_t *interrupted,
                       ltv_dtn_persist_result_t expected)
{
    const ltv_dtn_queue_storage_t io = backend(memory);
    assert(ltv_dtn_queue_persistence_open(persistence, queue, 1u, 4u, &io,
                                          loaded, interrupted) == expected);
}

static ltv_dtn_persist_result_t open_store_as(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    memory_store_t *memory, uint16_t local_id, size_t capacity,
    bool *loaded, size_t *interrupted)
{
    const ltv_dtn_queue_storage_t io = backend(memory);
    return ltv_dtn_queue_persistence_open(persistence, queue, local_id,
                                          capacity, &io, loaded, interrupted);
}

static ltv_dtn_message_t get_message(const ltv_dtn_queue_t *queue,
                                    ltv_dtn_message_id_t id)
{
    ltv_dtn_message_t message = {0};
    assert(ltv_dtn_queue_get(queue, id, &message) == LTV_DTN_QUEUE_OK);
    return message;
}

static ltv_dtn_message_id_t add(ltv_dtn_queue_persistence_t *persistence,
                                ltv_dtn_queue_t *queue, uint16_t destination,
                                const char *content)
{
    ltv_dtn_message_id_t id = {0};
    assert(ltv_dtn_queue_persistence_enqueue(
               persistence, queue, destination, (const uint8_t *)content,
               strlen(content), &id) == LTV_DTN_PERSIST_OK);
    return id;
}

static void test_restart_retains_entries_states_and_sequence(void)
{
    memory_store_t memory = {0};
    ltv_dtn_queue_persistence_t persistence = {0};
    ltv_dtn_queue_t queue = {0};
    bool loaded = true;
    size_t interrupted = 99u;
    open_store(&persistence, &queue, &memory, &loaded, &interrupted,
               LTV_DTN_PERSIST_OK);
    assert(!loaded && interrupted == 0u && queue.next_sequence == 1u);

    const ltv_dtn_message_id_t pending = add(&persistence, &queue, 2u, "pending-A");
    const ltv_dtn_message_id_t acked = add(&persistence, &queue, 2u, "acked-B");
    const ltv_dtn_message_id_t failed = add(&persistence, &queue, 2u, "failed-C");
    assert(pending.sequence == 1u && acked.sequence == 2u && failed.sequence == 3u);
    assert(ltv_dtn_queue_persistence_mark_in_flight(&persistence, &queue,
                                                     acked) == LTV_DTN_PERSIST_OK);
    assert(ltv_dtn_queue_persistence_mark_acked_volatile(
               &persistence, &queue, acked) == LTV_DTN_PERSIST_OK);
    assert(ltv_dtn_queue_persistence_mark_in_flight(&persistence, &queue,
                                                     failed) == LTV_DTN_PERSIST_OK);
    assert(ltv_dtn_queue_persistence_mark_failed(&persistence, &queue,
                                                  failed) == LTV_DTN_PERSIST_OK);

    ltv_dtn_queue_persistence_t after_reset = {0};
    ltv_dtn_queue_t restored = {0};
    open_store(&after_reset, &restored, &memory, &loaded, &interrupted,
               LTV_DTN_PERSIST_OK);
    assert(loaded && interrupted == 0u && restored.count == 3u);
    assert(restored.next_sequence == 4u);
    ltv_dtn_message_t message = get_message(&restored, pending);
    assert(message.state == LTV_DTN_MESSAGE_PENDING);
    assert(message.destination_id == 2u && message.content_len == strlen("pending-A"));
    assert(memcmp(message.content, "pending-A", message.content_len) == 0);
    assert(get_message(&restored, acked).state == LTV_DTN_MESSAGE_ACKED_VOLATILE);
    assert(get_message(&restored, failed).state == LTV_DTN_MESSAGE_FAILED);

    assert(ltv_dtn_queue_persistence_remove(&after_reset, &restored, acked) ==
           LTV_DTN_PERSIST_OK);
    ltv_dtn_queue_persistence_t after_drop_reset = {0};
    ltv_dtn_queue_t after_drop = {0};
    open_store(&after_drop_reset, &after_drop, &memory, &loaded, &interrupted,
               LTV_DTN_PERSIST_OK);
    assert(loaded && after_drop.count == 2u && after_drop.next_sequence == 4u);
    assert(ltv_dtn_queue_get(&after_drop, acked, &message) ==
           LTV_DTN_QUEUE_NOT_FOUND);
    const ltv_dtn_message_id_t next = add(&after_drop_reset, &after_drop, 2u,
                                          "after-reset");
    assert(next.sequence == 4u);
    puts("PASS: persistent queue restart restores content, states, explicit DROP and monotonic sequence");
}

static void test_interrupted_attempt_recovers_failed_without_retry(void)
{
    memory_store_t memory = {0};
    ltv_dtn_queue_persistence_t persistence = {0};
    ltv_dtn_queue_t queue = {0};
    bool loaded = false;
    size_t interrupted = 0u;
    open_store(&persistence, &queue, &memory, &loaded, &interrupted,
               LTV_DTN_PERSIST_OK);
    const ltv_dtn_message_id_t id = add(&persistence, &queue, 2u, "one-shot");
    assert(ltv_dtn_queue_persistence_mark_in_flight(&persistence, &queue, id) ==
           LTV_DTN_PERSIST_OK);

    ltv_dtn_queue_persistence_t after_reset = {0};
    ltv_dtn_queue_t recovered = {0};
    open_store(&after_reset, &recovered, &memory, &loaded, &interrupted,
               LTV_DTN_PERSIST_OK);
    assert(loaded && interrupted == 1u && recovered.count == 1u);
    assert(get_message(&recovered, id).state == LTV_DTN_MESSAGE_FAILED);
    assert(memory.save_calls == 3u); /* ADD, IN_FLIGHT, recovery-to-FAILED */

    ltv_dtn_queue_persistence_t second_reset = {0};
    ltv_dtn_queue_t stable = {0};
    open_store(&second_reset, &stable, &memory, &loaded, &interrupted,
               LTV_DTN_PERSIST_OK);
    assert(loaded && interrupted == 0u);
    assert(get_message(&stable, id).state == LTV_DTN_MESSAGE_FAILED);
    puts("PASS: interrupted IN_FLIGHT is durably recovered as FAILED with no automatic resend");
}

static void test_failed_writes_and_invalid_snapshots_are_safe(void)
{
    memory_store_t memory = {0};
    ltv_dtn_queue_persistence_t persistence = {0};
    ltv_dtn_queue_t queue = {0};
    bool loaded = false;
    size_t interrupted = 0u;
    open_store(&persistence, &queue, &memory, &loaded, &interrupted,
               LTV_DTN_PERSIST_OK);

    ltv_dtn_message_id_t id = {.origin_id = 99u, .sequence = 99u};
    memory.fail_saves = 1u;
    assert(ltv_dtn_queue_persistence_enqueue(
               &persistence, &queue, 2u, (const uint8_t *)"not-committed", 13u,
               &id) == LTV_DTN_PERSIST_STORAGE_ERROR);
    assert(id.origin_id == 0u && id.sequence == 0u);
    assert(queue.count == 0u && queue.next_sequence == 1u && !memory.present);
    assert(!persistence.ready);

    ltv_dtn_queue_persistence_t recovered_store = {0};
    ltv_dtn_queue_t recovered_queue = {0};
    open_store(&recovered_store, &recovered_queue, &memory, &loaded, &interrupted,
               LTV_DTN_PERSIST_OK);
    assert(!loaded && recovered_store.ready);
    id = add(&recovered_store, &recovered_queue, 2u, "kept");
    memory.fail_saves = 1u;
    assert(ltv_dtn_queue_persistence_mark_in_flight(&recovered_store,
                                                     &recovered_queue, id) ==
           LTV_DTN_PERSIST_STORAGE_ERROR);
    assert(!recovered_store.ready);
    assert(get_message(&recovered_queue, id).state == LTV_DTN_MESSAGE_PENDING);

    ltv_dtn_queue_persistence_t after_failed_transition = {0};
    ltv_dtn_queue_t after_failed_transition_queue = {0};
    open_store(&after_failed_transition, &after_failed_transition_queue,
               &memory, &loaded, &interrupted, LTV_DTN_PERSIST_OK);
    assert(loaded && get_message(&after_failed_transition_queue, id).state ==
                        LTV_DTN_MESSAGE_PENDING);
    assert(ltv_dtn_queue_persistence_mark_in_flight(
               &after_failed_transition, &after_failed_transition_queue, id) ==
           LTV_DTN_PERSIST_OK);
    assert(ltv_dtn_queue_persistence_mark_failed(
               &after_failed_transition, &after_failed_transition_queue, id) ==
           LTV_DTN_PERSIST_OK);

    memory.fail_saves = 1u;
    assert(ltv_dtn_queue_persistence_remove(
               &after_failed_transition, &after_failed_transition_queue, id) ==
           LTV_DTN_PERSIST_STORAGE_ERROR);
    assert(get_message(&after_failed_transition_queue, id).state ==
           LTV_DTN_MESSAGE_FAILED);
    assert(ltv_dtn_queue_count(&after_failed_transition_queue) == 1u);

    ltv_dtn_queue_persistence_t before_drop_retry = {0};
    ltv_dtn_queue_t before_drop_retry_queue = {0};
    open_store(&before_drop_retry, &before_drop_retry_queue, &memory, &loaded,
               &interrupted, LTV_DTN_PERSIST_OK);
    assert(loaded && get_message(&before_drop_retry_queue, id).state ==
                        LTV_DTN_MESSAGE_FAILED);
    assert(ltv_dtn_queue_persistence_remove(&before_drop_retry,
                                             &before_drop_retry_queue, id) ==
           LTV_DTN_PERSIST_OK);
    assert(before_drop_retry_queue.count == 0u);

    ltv_dtn_queue_t source = {0};
    assert(ltv_dtn_queue_init(&source, 1u, 4u) == LTV_DTN_QUEUE_OK);
    uint8_t snapshot[LTV_DTN_QUEUE_SNAPSHOT_MAX_SIZE] = {0};
    size_t snapshot_len = 0u;
    assert(ltv_dtn_queue_snapshot_encode(&source, snapshot, sizeof(snapshot),
                                         &snapshot_len) == LTV_DTN_SNAPSHOT_OK);
    memory.present = true;
    memcpy(memory.bytes, snapshot, snapshot_len);
    memory.length = snapshot_len;
    const unsigned writes_before_corruption = memory.save_calls;
    memory.bytes[memory.length - 1u] ^= 0x01u;

    ltv_dtn_queue_persistence_t corrupt_store = {0};
    ltv_dtn_queue_t unavailable = {0};
    open_store(&corrupt_store, &unavailable, &memory, &loaded, &interrupted,
               LTV_DTN_PERSIST_BAD_CHECKSUM);
    assert(!corrupt_store.ready && memory.save_calls == writes_before_corruption);

    memory.bytes[memory.length - 1u] ^= 0x01u;
    memory.bytes[4] = (uint8_t)(LTV_DTN_QUEUE_SNAPSHOT_VERSION + 1u);
    ltv_dtn_queue_persistence_t unknown_version = {0};
    open_store(&unknown_version, &unavailable, &memory, &loaded, &interrupted,
               LTV_DTN_PERSIST_UNSUPPORTED_VERSION);
    assert(!unknown_version.ready && memory.save_calls == writes_before_corruption);

    memory.bytes[4] = LTV_DTN_QUEUE_SNAPSHOT_VERSION;
    memory.bytes[5] = UINT8_MAX;
    ltv_dtn_queue_persistence_t invalid_snapshot = {0};
    open_store(&invalid_snapshot, &unavailable, &memory, &loaded, &interrupted,
               LTV_DTN_PERSIST_SNAPSHOT_INVALID);
    assert(!invalid_snapshot.ready && memory.save_calls == writes_before_corruption);

    memory.bytes[5] = 4u;
    memory.fail_load = true;
    ltv_dtn_queue_persistence_t read_error = {0};
    open_store(&read_error, &unavailable, &memory, &loaded, &interrupted,
               LTV_DTN_PERSIST_STORAGE_ERROR);
    assert(!read_error.ready && memory.save_calls == writes_before_corruption);
    puts("PASS: write failures roll back RAM mutations; DROP and invalid storage never silently erase messages");
}

static void test_sequence_exhaustion_and_profile_mismatch_are_safe(void)
{
    memory_store_t memory = {0};
    ltv_dtn_queue_t source = {0};
    assert(ltv_dtn_queue_init(&source, 1u, 4u) == LTV_DTN_QUEUE_OK);
    source.next_sequence = UINT32_MAX;
    ltv_dtn_message_id_t last_id = {0};
    assert(ltv_dtn_queue_enqueue(&source, 2u, (const uint8_t *)"last", 4u,
                                 &last_id) == LTV_DTN_QUEUE_OK);
    assert(last_id.origin_id == 1u && last_id.sequence == UINT32_MAX);
    assert(source.sequence_exhausted);

    size_t snapshot_len = 0u;
    assert(ltv_dtn_queue_snapshot_encode(&source, memory.bytes,
                                         sizeof(memory.bytes),
                                         &snapshot_len) == LTV_DTN_SNAPSHOT_OK);
    memory.length = snapshot_len;
    memory.present = true;

    ltv_dtn_queue_persistence_t restored_repo = {0};
    ltv_dtn_queue_t restored = {0};
    bool loaded = false;
    size_t interrupted = 0u;
    assert(open_store_as(&restored_repo, &restored, &memory, 1u, 4u,
                         &loaded, &interrupted) == LTV_DTN_PERSIST_OK);
    assert(loaded && restored.sequence_exhausted &&
           restored.next_sequence == UINT32_MAX);
    const unsigned save_calls = memory.save_calls;
    ltv_dtn_message_id_t rejected_id = {0};
    assert(ltv_dtn_queue_persistence_enqueue(
               &restored_repo, &restored, 2u, (const uint8_t *)"no-reuse", 8u,
               &rejected_id) == LTV_DTN_PERSIST_SEQUENCE_EXHAUSTED);
    assert(rejected_id.origin_id == 0u && rejected_id.sequence == 0u);
    assert(memory.save_calls == save_calls && restored.count == 1u);

    uint8_t original[LTV_DTN_QUEUE_SNAPSHOT_MAX_SIZE] = {0};
    memcpy(original, memory.bytes, memory.length);
    const size_t original_len = memory.length;
    ltv_dtn_queue_persistence_t wrong_node_repo = {0};
    ltv_dtn_queue_t wrong_node_queue = {0};
    assert(open_store_as(&wrong_node_repo, &wrong_node_queue, &memory, 2u, 4u,
                         &loaded, &interrupted) ==
           LTV_DTN_PERSIST_SNAPSHOT_INVALID);
    assert(!wrong_node_repo.ready && memory.length == original_len &&
           memcmp(memory.bytes, original, original_len) == 0);

    ltv_dtn_queue_persistence_t wrong_capacity_repo = {0};
    ltv_dtn_queue_t wrong_capacity_queue = {0};
    assert(open_store_as(&wrong_capacity_repo, &wrong_capacity_queue, &memory,
                         1u, 3u, &loaded, &interrupted) ==
           LTV_DTN_PERSIST_SNAPSHOT_INVALID);
    assert(!wrong_capacity_repo.ready && memory.length == original_len &&
           memcmp(memory.bytes, original, original_len) == 0);
    assert(memory.save_calls == save_calls);
    puts("PASS: sequence exhaustion survives restart; mismatched node/capacity preserve the snapshot without reusing IDs");
}

int main(void)
{
    test_restart_retains_entries_states_and_sequence();
    test_interrupted_attempt_recovers_failed_without_retry();
    test_failed_writes_and_invalid_snapshots_are_safe();
    test_sequence_exhaustion_and_profile_mismatch_are_safe();
    return 0;
}
