#ifndef LTV_DTN_QUEUE_NVS_H
#define LTV_DTN_QUEUE_NVS_H

#include <stdbool.h>
#include <stddef.h>

#include "dtn_queue_storage.h"
#include "esp_err.h"
#include "nvs.h"

typedef struct {
    nvs_handle_t handle;
    bool opened;
    char key[NVS_KEY_NAME_MAX_SIZE];
} ltv_dtn_queue_nvs_t;

/* Initializes default NVS and opens a project namespace without erasing it. */
esp_err_t ltv_dtn_queue_nvs_open(ltv_dtn_queue_nvs_t *backend,
                                 ltv_dtn_queue_storage_t *storage);
/* Opens an independent namespace/key in the same default NVS partition.
 * Namespace and key must fit the ESP-IDF v5.5.6 NVS name limits. */
esp_err_t ltv_dtn_queue_nvs_open_named(ltv_dtn_queue_nvs_t *backend,
                                       ltv_dtn_queue_storage_t *storage,
                                       const char *namespace_name,
                                       const char *key);
void ltv_dtn_queue_nvs_close(ltv_dtn_queue_nvs_t *backend);

#endif
