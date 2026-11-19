#include "dtn_queue_persistence.h"

#include <string.h>

#include "dtn_queue_snapshot.h"

static ltv_dtn_persist_result_t map_queue_result(ltv_dtn_queue_result_t result)
{
    switch (result) {
    case LTV_DTN_QUEUE_OK: return LTV_DTN_PERSIST_OK;
    case LTV_DTN_QUEUE_INVALID: return LTV_DTN_PERSIST_INVALID;
    case LTV_DTN_QUEUE_FULL: return LTV_DTN_PERSIST_QUEUE_FULL;
    case LTV_DTN_QUEUE_NOT_FOUND: return LTV_DTN_PERSIST_NOT_FOUND;
    case LTV_DTN_QUEUE_BAD_STATE: return LTV_DTN_PERSIST_BAD_STATE;
    case LTV_DTN_QUEUE_SEQUENCE_EXHAUSTED:
        return LTV_DTN_PERSIST_SEQUENCE_EXHAUSTED;
    case LTV_DTN_QUEUE_DUPLICATE: return LTV_DTN_PERSIST_DUPLICATE;
    case LTV_DTN_QUEUE_ID_CONFLICT: return LTV_DTN_PERSIST_ID_CONFLICT;
    default: return LTV_DTN_PERSIST_INVALID;
    }
}

static ltv_dtn_persist_result_t save_candidate(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    const ltv_dtn_queue_t *candidate)
{
    uint8_t snapshot[LTV_DTN_QUEUE_SNAPSHOT_MAX_SIZE] = {0};
    size_t snapshot_len = 0u;
    const ltv_dtn_snapshot_result_t encoded =
        ltv_dtn_queue_snapshot_encode(candidate, snapshot, sizeof(snapshot),
                                      &snapshot_len);
    if (encoded != LTV_DTN_SNAPSHOT_OK) return LTV_DTN_PERSIST_INVALID;
    if (persistence->storage.save(persistence->storage.context, snapshot,
                                  snapshot_len) != LTV_DTN_STORAGE_OK) {
        /* A backend may have an ambiguous low-level commit after an error.
         * Freeze further writes until reopen resolves the durable snapshot. */
        persistence->ready = false;
        return LTV_DTN_PERSIST_STORAGE_ERROR;
    }
    *queue = *candidate;
    return LTV_DTN_PERSIST_OK;
}

ltv_dtn_persist_result_t ltv_dtn_queue_persistence_open(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    uint16_t local_origin_id, size_t capacity,
    const ltv_dtn_queue_storage_t *storage, bool *loaded,
    size_t *interrupted_attempts)
{
    if (loaded != NULL) *loaded = false;
    if (interrupted_attempts != NULL) *interrupted_attempts = 0u;
    if (persistence == NULL || queue == NULL || storage == NULL ||
        storage->load == NULL || storage->save == NULL || loaded == NULL ||
        interrupted_attempts == NULL) {
        return LTV_DTN_PERSIST_INVALID;
    }
    persistence->ready = false;
    persistence->storage = *storage;

    ltv_dtn_queue_t candidate = {0};
    if (ltv_dtn_queue_init(&candidate, local_origin_id, capacity) !=
        LTV_DTN_QUEUE_OK) {
        return LTV_DTN_PERSIST_INVALID;
    }

    uint8_t snapshot[LTV_DTN_QUEUE_SNAPSHOT_MAX_SIZE] = {0};
    size_t snapshot_len = 0u;
    const ltv_dtn_storage_result_t read_result =
        persistence->storage.load(persistence->storage.context, snapshot,
                                  sizeof(snapshot), &snapshot_len);
    if (read_result == LTV_DTN_STORAGE_NOT_FOUND) {
        *queue = candidate;
        persistence->ready = true;
        return LTV_DTN_PERSIST_OK;
    }
    if (read_result != LTV_DTN_STORAGE_OK) {
        return read_result == LTV_DTN_STORAGE_BUFFER_TOO_SMALL ?
               LTV_DTN_PERSIST_CORRUPT : LTV_DTN_PERSIST_STORAGE_ERROR;
    }

    const ltv_dtn_snapshot_result_t decoded =
        ltv_dtn_queue_snapshot_decode(snapshot, snapshot_len,
                                      local_origin_id, capacity, &candidate);
    if (decoded == LTV_DTN_SNAPSHOT_UNSUPPORTED_VERSION) {
        return LTV_DTN_PERSIST_UNSUPPORTED_VERSION;
    }
    if (decoded == LTV_DTN_SNAPSHOT_BAD_CRC) {
        return LTV_DTN_PERSIST_BAD_CHECKSUM;
    }
    if (decoded != LTV_DTN_SNAPSHOT_OK) {
        return LTV_DTN_PERSIST_SNAPSHOT_INVALID;
    }

    size_t recovered = 0u;
    for (size_t i = 0u; i < candidate.count; ++i) {
        if (candidate.entries[i].state == LTV_DTN_MESSAGE_IN_FLIGHT) {
            const ltv_dtn_queue_result_t transition =
                ltv_dtn_queue_mark_failed(&candidate,
                                          candidate.entries[i].id);
            if (transition != LTV_DTN_QUEUE_OK) {
                return map_queue_result(transition);
            }
            ++recovered;
        }
    }
    if (recovered > 0u) {
        const ltv_dtn_persist_result_t saved =
            save_candidate(persistence, queue, &candidate);
        if (saved != LTV_DTN_PERSIST_OK) return saved;
    } else {
        *queue = candidate;
    }
    *loaded = true;
    *interrupted_attempts = recovered;
    persistence->ready = true;
    return LTV_DTN_PERSIST_OK;
}

ltv_dtn_persist_result_t ltv_dtn_queue_persistence_enqueue(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    uint16_t destination_id, const uint8_t *content, size_t content_len,
    ltv_dtn_message_id_t *id)
{
    if (id != NULL) *id = (ltv_dtn_message_id_t){0};
    if (persistence == NULL || queue == NULL || !persistence->ready ||
        id == NULL) {
        return persistence == NULL || queue == NULL || id == NULL ?
               LTV_DTN_PERSIST_INVALID : LTV_DTN_PERSIST_NOT_READY;
    }
    ltv_dtn_queue_t candidate = *queue;
    ltv_dtn_message_id_t candidate_id = {0};
    const ltv_dtn_queue_result_t queued =
        ltv_dtn_queue_enqueue(&candidate, destination_id, content, content_len,
                              &candidate_id);
    if (queued != LTV_DTN_QUEUE_OK) return map_queue_result(queued);
    const ltv_dtn_persist_result_t saved =
        save_candidate(persistence, queue, &candidate);
    if (saved == LTV_DTN_PERSIST_OK) *id = candidate_id;
    return saved;
}

ltv_dtn_persist_result_t ltv_dtn_queue_persistence_import_received(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id, uint16_t destination_id,
    const uint8_t *content, size_t content_len)
{
    if (persistence == NULL || queue == NULL) return LTV_DTN_PERSIST_INVALID;
    if (!persistence->ready) return LTV_DTN_PERSIST_NOT_READY;

    ltv_dtn_queue_t candidate = *queue;
    const ltv_dtn_queue_result_t imported =
        ltv_dtn_queue_import_received(&candidate, id, destination_id,
                                      content, content_len);
    if (imported == LTV_DTN_QUEUE_DUPLICATE ||
        imported == LTV_DTN_QUEUE_ID_CONFLICT) {
        return map_queue_result(imported);
    }
    if (imported != LTV_DTN_QUEUE_OK) return map_queue_result(imported);
    return save_candidate(persistence, queue, &candidate);
}

typedef enum {
    TRANSITION_IN_FLIGHT,
    TRANSITION_ACKED,
    TRANSITION_ACKED_DURABLE,
    TRANSITION_FAILED
} transition_kind_t;

static ltv_dtn_persist_result_t persist_transition(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id, transition_kind_t kind)
{
    if (persistence == NULL || queue == NULL) return LTV_DTN_PERSIST_INVALID;
    if (!persistence->ready) return LTV_DTN_PERSIST_NOT_READY;
    ltv_dtn_queue_t candidate = *queue;
    ltv_dtn_queue_result_t result = LTV_DTN_QUEUE_INVALID;
    switch (kind) {
    case TRANSITION_IN_FLIGHT:
        result = ltv_dtn_queue_mark_in_flight(&candidate, id);
        break;
    case TRANSITION_ACKED:
        result = ltv_dtn_queue_mark_acked_volatile(&candidate, id);
        break;
    case TRANSITION_ACKED_DURABLE:
        result = ltv_dtn_queue_mark_acked_durable(&candidate, id);
        break;
    case TRANSITION_FAILED:
        result = ltv_dtn_queue_mark_failed(&candidate, id);
        break;
    default:
        return LTV_DTN_PERSIST_INVALID;
    }
    if (result != LTV_DTN_QUEUE_OK) return map_queue_result(result);
    return save_candidate(persistence, queue, &candidate);
}

ltv_dtn_persist_result_t ltv_dtn_queue_persistence_mark_in_flight(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id)
{
    return persist_transition(persistence, queue, id, TRANSITION_IN_FLIGHT);
}

ltv_dtn_persist_result_t ltv_dtn_queue_persistence_mark_acked_volatile(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id)
{
    return persist_transition(persistence, queue, id, TRANSITION_ACKED);
}

ltv_dtn_persist_result_t ltv_dtn_queue_persistence_mark_acked_durable(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id)
{
    return persist_transition(persistence, queue, id,
                              TRANSITION_ACKED_DURABLE);
}

ltv_dtn_persist_result_t ltv_dtn_queue_persistence_mark_failed(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id)
{
    return persist_transition(persistence, queue, id, TRANSITION_FAILED);
}

ltv_dtn_persist_result_t ltv_dtn_queue_persistence_remove(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    ltv_dtn_message_id_t id)
{
    if (persistence == NULL || queue == NULL) return LTV_DTN_PERSIST_INVALID;
    if (!persistence->ready) return LTV_DTN_PERSIST_NOT_READY;
    ltv_dtn_queue_t candidate = *queue;
    const ltv_dtn_queue_result_t result = ltv_dtn_queue_remove(&candidate, id);
    if (result != LTV_DTN_QUEUE_OK) return map_queue_result(result);
    return save_candidate(persistence, queue, &candidate);
}

const char *ltv_dtn_persist_result_name(ltv_dtn_persist_result_t result)
{
    switch (result) {
    case LTV_DTN_PERSIST_OK: return "OK";
    case LTV_DTN_PERSIST_INVALID: return "INVALID";
    case LTV_DTN_PERSIST_NOT_READY: return "NOT_READY";
    case LTV_DTN_PERSIST_STORAGE_ERROR: return "STORAGE_ERROR";
    case LTV_DTN_PERSIST_CORRUPT: return "SNAPSHOT_TOO_LARGE_OR_CORRUPT";
    case LTV_DTN_PERSIST_SNAPSHOT_INVALID: return "INVALID_SNAPSHOT";
    case LTV_DTN_PERSIST_UNSUPPORTED_VERSION: return "UNSUPPORTED_SNAPSHOT_VERSION";
    case LTV_DTN_PERSIST_BAD_CHECKSUM: return "SNAPSHOT_CRC_MISMATCH";
    case LTV_DTN_PERSIST_QUEUE_FULL: return "QUEUE_FULL";
    case LTV_DTN_PERSIST_NOT_FOUND: return "NOT_FOUND";
    case LTV_DTN_PERSIST_BAD_STATE: return "BAD_STATE";
    case LTV_DTN_PERSIST_SEQUENCE_EXHAUSTED: return "SEQUENCE_EXHAUSTED";
    case LTV_DTN_PERSIST_DUPLICATE: return "DUPLICATE_ALREADY_STORED";
    case LTV_DTN_PERSIST_ID_CONFLICT: return "MESSAGE_ID_CONTENT_CONFLICT";
    default: return "UNKNOWN";
    }
}
