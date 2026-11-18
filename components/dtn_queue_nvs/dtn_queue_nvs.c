#include "dtn_queue_nvs.h"

#include "esp_log.h"
#include "nvs_flash.h"

#include "dtn_queue_snapshot.h"

static const char *TAG = "ltv_queue_nvs";
static const char *NVS_NAMESPACE = "ltv_queue";
static const char *NVS_KEY = "snapshot";

static ltv_dtn_storage_result_t nvs_load(void *context, uint8_t *buffer,
                                         size_t capacity, size_t *length)
{
    ltv_dtn_queue_nvs_t *backend = context;
    if (backend == NULL || !backend->opened || buffer == NULL || length == NULL) {
        return LTV_DTN_STORAGE_IO_ERROR;
    }
    *length = 0u;
    size_t required = 0u;
    esp_err_t ret = nvs_get_blob(backend->handle, NVS_KEY, NULL, &required);
    if (ret == ESP_ERR_NVS_NOT_FOUND) return LTV_DTN_STORAGE_NOT_FOUND;
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "NVS snapshot size read failed: %s", esp_err_to_name(ret));
        return LTV_DTN_STORAGE_IO_ERROR;
    }
    if (required > capacity) {
        ESP_LOGE(TAG, "NVS snapshot too large: bytes=%u capacity=%u; data preserved",
                 (unsigned)required, (unsigned)capacity);
        return LTV_DTN_STORAGE_BUFFER_TOO_SMALL;
    }
    size_t actual = required;
    ret = nvs_get_blob(backend->handle, NVS_KEY, buffer, &actual);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "NVS snapshot read failed: %s", esp_err_to_name(ret));
        return LTV_DTN_STORAGE_IO_ERROR;
    }
    *length = actual;
    return LTV_DTN_STORAGE_OK;
}

static ltv_dtn_storage_result_t nvs_save(void *context, const uint8_t *buffer,
                                         size_t length)
{
    ltv_dtn_queue_nvs_t *backend = context;
    if (backend == NULL || !backend->opened || buffer == NULL || length == 0u ||
        length > LTV_DTN_QUEUE_SNAPSHOT_MAX_SIZE) {
        return LTV_DTN_STORAGE_IO_ERROR;
    }
    esp_err_t ret = nvs_set_blob(backend->handle, NVS_KEY, buffer, length);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "NVS snapshot set failed: %s; queue mutation not confirmed",
                 esp_err_to_name(ret));
        return LTV_DTN_STORAGE_IO_ERROR;
    }
    ret = nvs_commit(backend->handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "NVS snapshot commit failed: %s; queue mutation not confirmed",
                 esp_err_to_name(ret));
        return LTV_DTN_STORAGE_IO_ERROR;
    }
    return LTV_DTN_STORAGE_OK;
}

esp_err_t ltv_dtn_queue_nvs_open(ltv_dtn_queue_nvs_t *backend,
                                 ltv_dtn_queue_storage_t *storage)
{
    if (backend == NULL || storage == NULL) return ESP_ERR_INVALID_ARG;
    *backend = (ltv_dtn_queue_nvs_t){0};
    *storage = (ltv_dtn_queue_storage_t){0};

    esp_err_t ret = nvs_flash_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s; no automatic erase was attempted",
                 esp_err_to_name(ret));
        return ret;
    }
    ret = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &backend->handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "NVS namespace open failed: %s; existing data preserved",
                 esp_err_to_name(ret));
        return ret;
    }
    backend->opened = true;
    *storage = (ltv_dtn_queue_storage_t){
        .context = backend,
        .load = nvs_load,
        .save = nvs_save
    };
    return ESP_OK;
}

void ltv_dtn_queue_nvs_close(ltv_dtn_queue_nvs_t *backend)
{
    if (backend != NULL && backend->opened) {
        nvs_close(backend->handle);
        backend->opened = false;
    }
}
