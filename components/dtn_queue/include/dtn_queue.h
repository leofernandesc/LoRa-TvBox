#ifndef LTV_DTN_QUEUE_H
#define LTV_DTN_QUEUE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "link_packet.h"

#define LTV_DTN_QUEUE_MAX_CAPACITY 4u
#define LTV_DTN_QUEUE_DEFAULT_CAPACITY 4u

typedef struct {
    uint16_t origin_id;
    uint32_t sequence;
} ltv_dtn_message_id_t;

typedef enum {
    LTV_DTN_MESSAGE_PENDING = 0,
    LTV_DTN_MESSAGE_IN_FLIGHT,
    LTV_DTN_MESSAGE_ACKED_VOLATILE,
    LTV_DTN_MESSAGE_FAILED,
    LTV_DTN_MESSAGE_ACKED_DURABLE,
    LTV_DTN_MESSAGE_STORED_DURABLE
} ltv_dtn_message_state_t;

typedef struct {
    ltv_dtn_message_id_t id;
    uint16_t destination_id;
    uint8_t content_len;
    uint8_t content[LTV_LINK_DATA_CONTENT_MAX];
    ltv_dtn_message_state_t state;
} ltv_dtn_message_t;

typedef enum {
    LTV_DTN_QUEUE_OK = 0,
    LTV_DTN_QUEUE_INVALID,
    LTV_DTN_QUEUE_FULL,
    LTV_DTN_QUEUE_NOT_FOUND,
    LTV_DTN_QUEUE_BAD_STATE,
    LTV_DTN_QUEUE_SEQUENCE_EXHAUSTED,
    LTV_DTN_QUEUE_DUPLICATE,
    LTV_DTN_QUEUE_ID_CONFLICT
} ltv_dtn_queue_result_t;

typedef struct {
    uint16_t local_origin_id;
    uint32_t next_sequence;
    size_t capacity;
    size_t count;
    bool initialized;
    bool sequence_exhausted;
    ltv_dtn_message_t entries[LTV_DTN_QUEUE_MAX_CAPACITY];
} ltv_dtn_queue_t;

/* Capacity is selected per instance and must be in [1, MAX_CAPACITY]. */
ltv_dtn_queue_result_t ltv_dtn_queue_init(ltv_dtn_queue_t *queue,
                                          uint16_t local_origin_id,
                                          size_t capacity);
size_t ltv_dtn_queue_count(const ltv_dtn_queue_t *queue);
size_t ltv_dtn_queue_capacity(const ltv_dtn_queue_t *queue);

/* IDs are monotonically allocated within this volatile queue lifetime. */
ltv_dtn_queue_result_t ltv_dtn_queue_enqueue(
    ltv_dtn_queue_t *queue, uint16_t destination_id,
    const uint8_t *content, size_t content_len, ltv_dtn_message_id_t *id);

/* Import one already validated message addressed to this node. A duplicate
 * with identical destination/content is reported without creating an entry;
 * a reused ID with different data is an explicit conflict. */
ltv_dtn_queue_result_t ltv_dtn_queue_import_received(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id,
    uint16_t destination_id, const uint8_t *content, size_t content_len);

ltv_dtn_queue_result_t ltv_dtn_queue_get(
    const ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id,
    ltv_dtn_message_t *message);
ltv_dtn_queue_result_t ltv_dtn_queue_get_at(
    const ltv_dtn_queue_t *queue, size_t index, ltv_dtn_message_t *message);
/* Returns the oldest PENDING item without changing its state. */
ltv_dtn_queue_result_t ltv_dtn_queue_select_pending(
    const ltv_dtn_queue_t *queue, ltv_dtn_message_t *message);

ltv_dtn_queue_result_t ltv_dtn_queue_mark_in_flight(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id);
ltv_dtn_queue_result_t ltv_dtn_queue_mark_acked_volatile(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id);
ltv_dtn_queue_result_t ltv_dtn_queue_mark_acked_durable(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id);
ltv_dtn_queue_result_t ltv_dtn_queue_mark_failed(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id);

/* Removal is explicit and limited to terminal states; no ACK auto-removes. */
ltv_dtn_queue_result_t ltv_dtn_queue_remove(
    ltv_dtn_queue_t *queue, ltv_dtn_message_id_t id);

const char *ltv_dtn_message_state_name(ltv_dtn_message_state_t state);
bool ltv_dtn_message_id_equal(ltv_dtn_message_id_t left,
                              ltv_dtn_message_id_t right);

#endif
