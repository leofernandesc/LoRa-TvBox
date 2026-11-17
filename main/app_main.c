#include <inttypes.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_idf_version.h"
#include "esp_system.h"
#include "esp_log.h"
#include "sdkconfig.h"
#include "ra02_radio.h"

static const char *TAG = "ltv_bench";

void app_main(void)
{
#if defined(CONFIG_LTV_ROLE_NODE_B)
    const char *role = "NODE_B";
#else
    const char *role = "NODE_A";
#endif
    ESP_LOGI(TAG, "LoRa-TvBox RA-02 bench / stage 1");
    ESP_LOGI(TAG, "ESP-IDF=%s, target=esp32, role=%s, node_id=%d",
             esp_get_idf_version(), role, CONFIG_LTV_NODE_ID);
    ESP_LOGW(TAG, "TX DISABLED: this firmware implements SPI diagnostics only");
    ESP_LOGI(TAG, "Radio SX1278/RA-02: SCK=%d MISO=%d MOSI=%d NSS=%d RESET=%d DIO0=%d SPI=%d Hz",
             CONFIG_LTV_RA02_SCK_GPIO, CONFIG_LTV_RA02_MISO_GPIO,
             CONFIG_LTV_RA02_MOSI_GPIO, CONFIG_LTV_RA02_NSS_GPIO,
             CONFIG_LTV_RA02_RESET_GPIO, CONFIG_LTV_RA02_DIO0_GPIO,
             CONFIG_LTV_RA02_SPI_CLOCK_HZ);

    uint8_t version = 0;
    esp_err_t err = ra02_radio_probe(&version);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "RA-02 SPI probe OK: RegVersion(0x42)=0x%02x", version);
    } else {
        ESP_LOGE(TAG, "RA-02 probe FAILED: RegVersion=0x%02x, reason=%s",
                 version, esp_err_to_name(err));
        ESP_LOGW(TAG, "Inspect 3.3V supply, common GND, SPI wiring and module orientation");
    }
    ra02_radio_deinit();
}
