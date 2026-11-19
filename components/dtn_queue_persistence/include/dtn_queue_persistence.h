#ifndef LTV_DTN_QUEUE_PERSISTENCE_H
#define LTV_DTN_QUEUE_PERSISTENCE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dtn_queue.h"
#include "dtn_queue_storage.h"

typedef enum {
    LTV_DTN_PERSIST_OK = 0,
    LTV_DTN_PERSIST_INVALID,
    LTV_DTN_PERSIST_NOT_READY,
    LTV_DTN_PERSIST_STORAGE_ERROR,
    LTV_DTN_PERSIST_CORRUPT,
    LTV_DTN_PERSIST_SNAPSHOT_INVALID,
    LTV_DTN_PERSIST_UNSUPPORTED_VERSION,
    LTV_DTN_PERSIST_BAD_CHECKSUM,
    LTV_DTN_PERSIST_QUEUE_FULL,
    LTV_DTN_PERSIST_NOT_FOUND,
    LTV_DTN_PERSIST_BAD_STATE,
    LTV_DTN_PERSIST_SEQUENCE_EXHAUSTED,
    LTV_DTN_PERSIST_DUPLICATE,
    LTV_DTN_PERSIST_ID_CONFLICT
} ltv_dtn_persist_result_t;

typedef struct {
    ltv_dtn_queue_storage_t storage;
    bool ready;
} ltv_dtn_queue_persistence_t;

/* Missing storage creates an empty queue. Invalid storage is never erased. */
ltv_dtn_persist_result_t ltv_dtn_queue_persistence_open(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    uint16_t local_origin_id, size_t capacity,
    const ltv_dtn_queue_storage_t *storage, bool *loaded,
    size_t *interrupted_attempts);

ltv_dtn_persist_result_t ltv_dtn_queue_persistence_enqueue(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    uint16_t destination_id, const uint8_t *content, size_t content_len,
    ltv_dtn_message_id_t *id);
/* Stores an inbound record before returning OK. DUPLICATE means an identical
 * record was already loaded from or committed to this storage backend. */
ltv_dtn_persist_result_t ltv_dtn_queue_persistence_import_received(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id, uint16_t destination_id,
    const uint8_t *content, size_t content_len);
ltv_dtn_persist_result_t ltv_dtn_queue_persistence_mark_in_flight(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id);
ltv_dtn_persist_result_t ltv_dtn_queue_persistence_mark_acked_volatile(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id);
ltv_dtn_persist_result_t ltv_dtn_queue_persistence_mark_acked_durable(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id);
ltv_dtn_persist_result_t ltv_dtn_queue_persistence_mark_failed(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id);
ltv_dtn_persist_result_t ltv_dtn_queue_persistence_remove(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id);

const char *ltv_dtn_persist_result_name(ltv_dtn_persist_result_t result);

#endif
