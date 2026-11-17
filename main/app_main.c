#include <stdint.h>

#include "esp_err.h"
#include "esp_idf_version.h"
#include "esp_system.h"
#include "esp_log.h"
#include "sdkconfig.h"
#include "ra02_radio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "ltv_bench";

void app_main(void)
{
#if defined(CONFIG_LTV_ROLE_NODE_B)
    const char *role = "NODE_B";
#else
    const char *role = "NODE_A";
#endif
    ESP_LOGI(TAG, "LoRa-TvBox RA-02 bench / stage 2B1 (RX-only)");
    ESP_LOGI(TAG, "ESP-IDF=%s, target=esp32, role=%s, node_id=%d",
             esp_get_idf_version(), role, CONFIG_LTV_NODE_ID);
    ESP_LOGW(TAG, "TX DISABLED: no TX/PA commands; RX-only diagnostic");
    ESP_LOGI(TAG, "Radio SX1278/RA-02: SCK=%d MISO=%d MOSI=%d NSS=%d RESET=%d DIO0=%d SPI=%d Hz",
             CONFIG_LTV_RA02_SCK_GPIO, CONFIG_LTV_RA02_MISO_GPIO,
             CONFIG_LTV_RA02_MOSI_GPIO, CONFIG_LTV_RA02_NSS_GPIO,
             CONFIG_LTV_RA02_RESET_GPIO, CONFIG_LTV_RA02_DIO0_GPIO,
             CONFIG_LTV_RA02_SPI_CLOCK_HZ);

    uint8_t version = 0;
    esp_err_t ret = ra02_radio_probe(&version);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "RA-02 probe FAILED: RegVersion=0x%02x reason=%s", version,
                 esp_err_to_name(ret));
        ra02_radio_deinit();
        return;
    }
    ESP_LOGI(TAG, "RA-02 SPI probe OK: RegVersion(0x42)=0x%02x", version);

    uint8_t mode = 0;
    ret = ra02_radio_enter_lora_standby(&mode);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "LoRa standby transition FAILED: %s", esp_err_to_name(ret));
        ra02_radio_deinit();
        return;
    }
    ESP_LOGI(TAG, "LoRa standby OK: RegOpMode(0x01)=0x%02x", mode);

    ra02_radio_status_t status = {0};
    ret = ra02_radio_read_status(&status);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "LoRa status FAILED: %s", esp_err_to_name(ret));
    } else {
        ESP_LOGI(TAG, "Read-only status: IRQ=0x%02x DIO_MAPPING1=0x%02x DIO0=%d",
                 status.irq_flags, status.dio_mapping1, status.dio0_level);
    }
    if (ret == ESP_OK) {
        uint32_t frequency_hz = 0;
        ret = ra02_radio_prepare_receive(&frequency_hz);
        if (ret == ESP_OK) {
            ESP_LOGI(TAG, "RX profile OK: center=%lu Hz, BW=125k SF7 CR4/5 CRC=ON",
                     (unsigned long)frequency_hz);
            ret = ra02_radio_start_receive();
            if (ret == ESP_OK) {
                ESP_LOGI(TAG, "RX continuous OK: RegOpMode(0x01)=0x8D; TX DISABLED");
                for (int i = 0; i < 5; ++i) {
                    vTaskDelay(pdMS_TO_TICKS(200));
                    ra02_radio_status_t rx_status = {0};
                    esp_err_t sample = ra02_radio_read_status(&rx_status);
                    if (sample != ESP_OK) {
                        ESP_LOGE(TAG, "RX status read failed: %s", esp_err_to_name(sample));
                        break;
                    }
                    ESP_LOGI(TAG, "RX-only sample %d: IRQ=0x%02x DIO0=%d",
                             i + 1, rx_status.irq_flags, rx_status.dio0_level);
                }
                esp_err_t stop = ra02_radio_stop_receive();
                if (stop == ESP_OK) {
                    ESP_LOGI(TAG, "RX stopped: LoRa standby restored");
                } else {
                    ESP_LOGE(TAG, "RX stop failed: %s", esp_err_to_name(stop));
                }
            } else {
                ESP_LOGE(TAG, "RX start failed: %s", esp_err_to_name(ret));
            }
        } else {
            ESP_LOGE(TAG, "RX profile failed: %s", esp_err_to_name(ret));
        }
    }
    ra02_radio_deinit();
}
