#include "dtn_queue_nvs.h"

#include <string.h>

#include "esp_log.h"
#include "nvs_flash.h"

#include "dtn_queue_snapshot.h"

static const char *TAG = "ltv_queue_nvs";
static const char *NVS_NAMESPACE = "ltv_queue";
static const char *NVS_KEY = "snapshot";
static bool default_nvs_initialized;

static bool valid_nvs_name(const char *name)
{
    if (name == NULL || name[0] == '\0') return false;
    size_t length = 0u;
    while (length < NVS_KEY_NAME_MAX_SIZE && name[length] != '\0') ++length;
    return length < NVS_KEY_NAME_MAX_SIZE;
}

static esp_err_t ensure_default_nvs_initialized(void)
{
    if (default_nvs_initialized) return ESP_OK;
    const esp_err_t ret = nvs_flash_init();
    if (ret == ESP_OK) default_nvs_initialized = true;
    return ret;
}

static ltv_dtn_storage_result_t nvs_load(void *context, uint8_t *buffer,
                                         size_t capacity, size_t *length)
{
    ltv_dtn_queue_nvs_t *backend = context;
    if (backend == NULL || !backend->opened || buffer == NULL || length == NULL) {
        return LTV_DTN_STORAGE_IO_ERROR;
    }
    *length = 0u;
    size_t required = 0u;
    esp_err_t ret = nvs_get_blob(backend->handle, backend->key, NULL, &required);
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
    ret = nvs_get_blob(backend->handle, backend->key, buffer, &actual);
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
    esp_err_t ret = nvs_set_blob(backend->handle, backend->key, buffer, length);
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

esp_err_t ltv_dtn_queue_nvs_open_named(ltv_dtn_queue_nvs_t *backend,
                                       ltv_dtn_queue_storage_t *storage,
                                       const char *namespace_name,
                                       const char *key)
{
    if (backend == NULL || storage == NULL ||
        !valid_nvs_name(namespace_name) || !valid_nvs_name(key)) {
        return ESP_ERR_INVALID_ARG;
    }
    *backend = (ltv_dtn_queue_nvs_t){0};
    *storage = (ltv_dtn_queue_storage_t){0};

    esp_err_t ret = ensure_default_nvs_initialized();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s; no automatic erase was attempted",
                 esp_err_to_name(ret));
        return ret;
    }
    ret = nvs_open(namespace_name, NVS_READWRITE, &backend->handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "NVS namespace open failed: %s; existing data preserved",
                 esp_err_to_name(ret));
        return ret;
    }
    memcpy(backend->key, key, strlen(key) + 1u);
    backend->opened = true;
    *storage = (ltv_dtn_queue_storage_t){
        .context = backend,
        .load = nvs_load,
        .save = nvs_save
    };
    return ESP_OK;
}

esp_err_t ltv_dtn_queue_nvs_open(ltv_dtn_queue_nvs_t *backend,
                                 ltv_dtn_queue_storage_t *storage)
{
    return ltv_dtn_queue_nvs_open_named(backend, storage,
                                        NVS_NAMESPACE, NVS_KEY);
}

void ltv_dtn_queue_nvs_close(ltv_dtn_queue_nvs_t *backend)
{
    if (backend != NULL && backend->opened) {
        nvs_close(backend->handle);
        backend->opened = false;
    }
}
