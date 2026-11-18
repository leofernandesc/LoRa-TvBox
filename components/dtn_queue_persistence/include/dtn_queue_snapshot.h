#ifndef LTV_DTN_QUEUE_SNAPSHOT_H
#define LTV_DTN_QUEUE_SNAPSHOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dtn_queue.h"

#define LTV_DTN_QUEUE_SNAPSHOT_VERSION 1u
#define LTV_DTN_QUEUE_SNAPSHOT_MAX_SIZE \
    (14u + LTV_DTN_QUEUE_MAX_CAPACITY * \
     (10u + LTV_LINK_DATA_CONTENT_MAX) + 4u)

typedef enum {
    LTV_DTN_SNAPSHOT_OK = 0,
    LTV_DTN_SNAPSHOT_INVALID,
    LTV_DTN_SNAPSHOT_UNSUPPORTED_VERSION,
    LTV_DTN_SNAPSHOT_BAD_CRC
} ltv_dtn_snapshot_result_t;

/* Version 1 is explicit little-endian bytes, never a C struct dump. */
ltv_dtn_snapshot_result_t ltv_dtn_queue_snapshot_encode(
    const ltv_dtn_queue_t *queue, uint8_t *buffer, size_t capacity,
    size_t *length);

ltv_dtn_snapshot_result_t ltv_dtn_queue_snapshot_decode(
    const uint8_t *buffer, size_t length, uint16_t expected_origin_id,
    size_t expected_capacity, ltv_dtn_queue_t *queue);

const char *ltv_dtn_snapshot_result_name(ltv_dtn_snapshot_result_t result);

#endif
