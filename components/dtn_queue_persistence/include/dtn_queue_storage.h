#ifndef LTV_DTN_QUEUE_STORAGE_H
#define LTV_DTN_QUEUE_STORAGE_H

#include <stddef.h>
#include <stdint.h>

/* Small backend interface; queue and snapshot code do not depend on NVS. */
typedef enum {
    LTV_DTN_STORAGE_OK = 0,
    LTV_DTN_STORAGE_NOT_FOUND,
    LTV_DTN_STORAGE_BUFFER_TOO_SMALL,
    LTV_DTN_STORAGE_IO_ERROR
} ltv_dtn_storage_result_t;

typedef struct {
    void *context;
    ltv_dtn_storage_result_t (*load)(void *context, uint8_t *buffer,
                                     size_t capacity, size_t *length);
    ltv_dtn_storage_result_t (*save)(void *context, const uint8_t *buffer,
                                     size_t length);
} ltv_dtn_queue_storage_t;

#endif
