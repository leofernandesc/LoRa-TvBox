#include "dtn_queue.h"

#include <string.h>

static size_t find_index(const ltv_dtn_queue_t *queue,
                         ltv_dtn_message_id_t id)
{
    for (size_t i = 0u; i < queue->count; ++i) {
        if (ltv_dtn_message_id_equal(queue->entries[i].id, id)) return i;
    }
    return queue->count;
}

static ltv_dtn_queue_result_t validate_queue(const ltv_dtn_queue_t *queue)
{
    if (queue == NULL || !queue->initialized || queue->local_origin_id == 0u ||
        queue->capacity == 0u || queue->capacity > LTV_DTN_QUEUE_MAX_CAPACITY ||
        queue->count > queue->capacity) {
        return LTV_DTN_QUEUE_INVALID;
    }
    return LTV_DTN_QUEUE_OK;
}

static ltv_dtn_queue_result_t find_message(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id, size_t *index)
{
    const ltv_dtn_queue_result_t valid = validate_queue(queue);
    if (valid != LTV_DTN_QUEUE_OK || index == NULL || id.origin_id == 0u ||
        id.sequence == 0u) {
        return LTV_DTN_QUEUE_INVALID;
    }
    *index = find_index(queue, id);
    return *index == queue->count ? LTV_DTN_QUEUE_NOT_FOUND : LTV_DTN_QUEUE_OK;
}

bool ltv_dtn_message_id_equal(ltv_dtn_message_id_t left,
                              ltv_dtn_message_id_t right)
{
    return left.origin_id == right.origin_id && left.sequence == right.sequence;
}

ltv_dtn_queue_result_t ltv_dtn_queue_init(ltv_dtn_queue_t *queue,
                                          uint16_t local_origin_id,
                                          size_t capacity)
{
    if (queue == NULL || local_origin_id == 0u || capacity == 0u ||
        capacity > LTV_DTN_QUEUE_MAX_CAPACITY) {
        return LTV_DTN_QUEUE_INVALID;
    }
    *queue = (ltv_dtn_queue_t){
        .local_origin_id = local_origin_id,
        .next_sequence = 1u,
        .capacity = capacity,
        .initialized = true
    };
    return LTV_DTN_QUEUE_OK;
}

size_t ltv_dtn_queue_count(const ltv_dtn_queue_t *queue)
{
    return validate_queue(queue) == LTV_DTN_QUEUE_OK ? queue->count : 0u;
}

size_t ltv_dtn_queue_capacity(const ltv_dtn_queue_t *queue)
{
    return validate_queue(queue) == LTV_DTN_QUEUE_OK ? queue->capacity : 0u;
}

ltv_dtn_queue_result_t ltv_dtn_queue_enqueue(
    ltv_dtn_queue_t *queue, uint16_t destination_id,
    const uint8_t *content, size_t content_len, ltv_dtn_message_id_t *id)
{
    const ltv_dtn_queue_result_t valid = validate_queue(queue);
    if (id != NULL) *id = (ltv_dtn_message_id_t){0};
    if (valid != LTV_DTN_QUEUE_OK || destination_id == 0u ||
        destination_id == queue->local_origin_id || content == NULL ||
        content_len == 0u || content_len > LTV_LINK_DATA_CONTENT_MAX) {
        return LTV_DTN_QUEUE_INVALID;
    }
    if (queue->count == queue->capacity) return LTV_DTN_QUEUE_FULL;
    if (id == NULL) return LTV_DTN_QUEUE_INVALID;
    if (queue->sequence_exhausted || queue->next_sequence == 0u) {
        return LTV_DTN_QUEUE_SEQUENCE_EXHAUSTED;
    }

    const uint32_t sequence = queue->next_sequence;
    if (sequence == UINT32_MAX) {
        queue->sequence_exhausted = true;
    } else {
        ++queue->next_sequence;
    }
    ltv_dtn_message_t *message = &queue->entries[queue->count++];
    *message = (ltv_dtn_message_t){
        .id = {.origin_id = queue->local_origin_id, .sequence = sequence},
        .destination_id = destination_id,
        .content_len = (uint8_t)content_len,
        .state = LTV_DTN_MESSAGE_PENDING
    };
    memcpy(message->content, content, content_len);
    *id = message->id;
    return LTV_DTN_QUEUE_OK;
}

ltv_dtn_queue_result_t ltv_dtn_queue_import_received(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id,
    uint16_t destination_id, const uint8_t *content, size_t content_len)
{
    const ltv_dtn_queue_result_t valid = validate_queue(queue);
    if (valid != LTV_DTN_QUEUE_OK || id.origin_id == 0u || id.sequence == 0u ||
        id.origin_id == queue->local_origin_id ||
        destination_id != queue->local_origin_id || content == NULL ||
        content_len == 0u || content_len > LTV_LINK_DATA_CONTENT_MAX) {
        return LTV_DTN_QUEUE_INVALID;
    }

    const size_t existing_index = find_index(queue, id);
    if (existing_index != queue->count) {
        const ltv_dtn_message_t *existing = &queue->entries[existing_index];
        if (existing->state == LTV_DTN_MESSAGE_STORED_DURABLE &&
            existing->destination_id == destination_id &&
            existing->content_len == content_len &&
            memcmp(existing->content, content, content_len) == 0) {
            return LTV_DTN_QUEUE_DUPLICATE;
        }
        return LTV_DTN_QUEUE_ID_CONFLICT;
    }
    if (queue->count == queue->capacity) return LTV_DTN_QUEUE_FULL;

    ltv_dtn_message_t *message = &queue->entries[queue->count++];
    *message = (ltv_dtn_message_t){
        .id = id,
        .destination_id = destination_id,
        .content_len = (uint8_t)content_len,
        .state = LTV_DTN_MESSAGE_STORED_DURABLE
    };
    memcpy(message->content, content, content_len);
    return LTV_DTN_QUEUE_OK;
}

ltv_dtn_queue_result_t ltv_dtn_queue_get(
    const ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id,
    ltv_dtn_message_t *message)
{
    const ltv_dtn_queue_result_t valid = validate_queue(queue);
    if (valid != LTV_DTN_QUEUE_OK || message == NULL || id.origin_id == 0u ||
        id.sequence == 0u) {
        return LTV_DTN_QUEUE_INVALID;
    }
    const size_t index = find_index(queue, id);
    if (index == queue->count) return LTV_DTN_QUEUE_NOT_FOUND;
    *message = queue->entries[index];
    return LTV_DTN_QUEUE_OK;
}

ltv_dtn_queue_result_t ltv_dtn_queue_get_at(
    const ltv_dtn_queue_t *queue, size_t index, ltv_dtn_message_t *message)
{
    const ltv_dtn_queue_result_t valid = validate_queue(queue);
    if (valid != LTV_DTN_QUEUE_OK || message == NULL) return LTV_DTN_QUEUE_INVALID;
    if (index >= queue->count) return LTV_DTN_QUEUE_NOT_FOUND;
    *message = queue->entries[index];
    return LTV_DTN_QUEUE_OK;
}

ltv_dtn_queue_result_t ltv_dtn_queue_select_pending(
    const ltv_dtn_queue_t *queue, ltv_dtn_message_t *message)
{
    const ltv_dtn_queue_result_t valid = validate_queue(queue);
    if (valid != LTV_DTN_QUEUE_OK || message == NULL) return LTV_DTN_QUEUE_INVALID;
    for (size_t i = 0u; i < queue->count; ++i) {
        if (queue->entries[i].state == LTV_DTN_MESSAGE_PENDING) {
            *message = queue->entries[i];
            return LTV_DTN_QUEUE_OK;
        }
    }
    return LTV_DTN_QUEUE_NOT_FOUND;
}

static ltv_dtn_queue_result_t transition(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id,
    ltv_dtn_message_state_t expected, ltv_dtn_message_state_t next)
{
    size_t index = 0u;
    const ltv_dtn_queue_result_t found = find_message(queue, id, &index);
    if (found != LTV_DTN_QUEUE_OK) return found;
    if (queue->entries[index].state != expected) return LTV_DTN_QUEUE_BAD_STATE;
    queue->entries[index].state = next;
    return LTV_DTN_QUEUE_OK;
}

ltv_dtn_queue_result_t ltv_dtn_queue_mark_in_flight(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id)
{
    return transition(queue, id, LTV_DTN_MESSAGE_PENDING,
                      LTV_DTN_MESSAGE_IN_FLIGHT);
}

ltv_dtn_queue_result_t ltv_dtn_queue_mark_acked_volatile(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id)
{
    return transition(queue, id, LTV_DTN_MESSAGE_IN_FLIGHT,
                      LTV_DTN_MESSAGE_ACKED_VOLATILE);
}

ltv_dtn_queue_result_t ltv_dtn_queue_mark_acked_durable(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id)
{
    return transition(queue, id, LTV_DTN_MESSAGE_IN_FLIGHT,
                      LTV_DTN_MESSAGE_ACKED_DURABLE);
}

ltv_dtn_queue_result_t ltv_dtn_queue_mark_failed(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id)
{
    return transition(queue, id, LTV_DTN_MESSAGE_IN_FLIGHT,
                      LTV_DTN_MESSAGE_FAILED);
}

ltv_dtn_queue_result_t ltv_dtn_queue_remove(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id)
{
    size_t index = 0u;
    const ltv_dtn_queue_result_t found = find_message(queue, id, &index);
    if (found != LTV_DTN_QUEUE_OK) return found;
    const ltv_dtn_message_state_t state = queue->entries[index].state;
    if (id.origin_id != queue->local_origin_id ||
        (state != LTV_DTN_MESSAGE_ACKED_VOLATILE &&
         state != LTV_DTN_MESSAGE_ACKED_DURABLE &&
         state != LTV_DTN_MESSAGE_FAILED)) {
        return LTV_DTN_QUEUE_BAD_STATE;
    }
    for (size_t i = index + 1u; i < queue->count; ++i) {
        queue->entries[i - 1u] = queue->entries[i];
    }
    --queue->count;
    memset(&queue->entries[queue->count], 0, sizeof(queue->entries[queue->count]));
    return LTV_DTN_QUEUE_OK;
}

const char *ltv_dtn_message_state_name(ltv_dtn_message_state_t state)
{
    switch (state) {
    case LTV_DTN_MESSAGE_PENDING: return "PENDING";
    case LTV_DTN_MESSAGE_IN_FLIGHT: return "IN_FLIGHT";
    case LTV_DTN_MESSAGE_ACKED_VOLATILE: return "ACKED_VOLATILE";
    case LTV_DTN_MESSAGE_FAILED: return "FAILED";
    case LTV_DTN_MESSAGE_ACKED_DURABLE: return "ACKED_DURABLE";
    case LTV_DTN_MESSAGE_STORED_DURABLE: return "STORED_DURABLE";
    default: return "INVALID";
    }
}
