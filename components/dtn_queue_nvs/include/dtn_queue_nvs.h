#ifndef LTV_DTN_QUEUE_NVS_H
#define LTV_DTN_QUEUE_NVS_H

#include <stdbool.h>

#include "dtn_queue_storage.h"
#include "esp_err.h"
#include "nvs.h"

typedef struct {
    nvs_handle_t handle;
    bool opened;
} ltv_dtn_queue_nvs_t;

/* Initializes default NVS and opens a project namespace without erasing it. */
esp_err_t ltv_dtn_queue_nvs_open(ltv_dtn_queue_nvs_t *backend,
                                 ltv_dtn_queue_storage_t *storage);
void ltv_dtn_queue_nvs_close(ltv_dtn_queue_nvs_t *backend);

#endif
