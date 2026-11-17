#include "ra02_radio.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "ra02_wire.h"

static const char *TAG = "ra02_radio";
static spi_device_handle_t s_device;
static bool s_bus_initialized;

void ra02_radio_deinit(void)
{
    if (s_device != NULL) {
        esp_err_t ret = spi_bus_remove_device(s_device);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "spi_bus_remove_device: %s", esp_err_to_name(ret));
        }
        s_device = NULL;
    }
    if (s_bus_initialized) {
        esp_err_t ret = spi_bus_free(SPI2_HOST);
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "spi_bus_free: %s", esp_err_to_name(ret));
        }
        s_bus_initialized = false;
    }
}

/* This milestone contains no register-write function or TX/PA control path. */
esp_err_t ra02_radio_probe(uint8_t *version)
{
    if (version == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *version = 0;
    if (s_device != NULL || s_bus_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    const int gpio_list[] = {
        CONFIG_LTV_RA02_SCK_GPIO, CONFIG_LTV_RA02_MISO_GPIO,
        CONFIG_LTV_RA02_MOSI_GPIO, CONFIG_LTV_RA02_NSS_GPIO,
        CONFIG_LTV_RA02_RESET_GPIO, CONFIG_LTV_RA02_DIO0_GPIO
    };
    for (size_t i = 0; i < sizeof(gpio_list) / sizeof(gpio_list[0]); ++i) {
        for (size_t j = i + 1; j < sizeof(gpio_list) / sizeof(gpio_list[0]); ++j) {
            if (gpio_list[i] == gpio_list[j]) {
                ESP_LOGE(TAG, "GPIO conflict: pin %d assigned more than once", gpio_list[i]);
                return ESP_ERR_INVALID_ARG;
            }
        }
    }
    if (!GPIO_IS_VALID_OUTPUT_GPIO(CONFIG_LTV_RA02_SCK_GPIO) ||
        !GPIO_IS_VALID_OUTPUT_GPIO(CONFIG_LTV_RA02_MOSI_GPIO) ||
        !GPIO_IS_VALID_OUTPUT_GPIO(CONFIG_LTV_RA02_NSS_GPIO) ||
        !GPIO_IS_VALID_OUTPUT_GPIO(CONFIG_LTV_RA02_RESET_GPIO) ||
        !GPIO_IS_VALID_GPIO(CONFIG_LTV_RA02_MISO_GPIO) ||
        !GPIO_IS_VALID_GPIO(CONFIG_LTV_RA02_DIO0_GPIO)) {
        ESP_LOGE(TAG, "Invalid GPIO configuration");
        return ESP_ERR_INVALID_ARG;
    }

    gpio_config_t reset_config = {
        .pin_bit_mask = (1ULL << CONFIG_LTV_RA02_RESET_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    esp_err_t ret = gpio_config(&reset_config);
    if (ret != ESP_OK) return ret;
    ret = gpio_set_level(CONFIG_LTV_RA02_RESET_GPIO, 1);
    if (ret != ESP_OK) return ret;

    gpio_config_t dio0_config = {
        .pin_bit_mask = (1ULL << CONFIG_LTV_RA02_DIO0_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    ret = gpio_config(&dio0_config);
    if (ret != ESP_OK) return ret;

    spi_bus_config_t bus_config = {
        .mosi_io_num = CONFIG_LTV_RA02_MOSI_GPIO,
        .miso_io_num = CONFIG_LTV_RA02_MISO_GPIO,
        .sclk_io_num = CONFIG_LTV_RA02_SCK_GPIO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4
    };
    ret = spi_bus_initialize(SPI2_HOST, &bus_config, SPI_DMA_DISABLED);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPI bus init failed: %s", esp_err_to_name(ret));
        return ret;
    }
    s_bus_initialized = true;

    spi_device_interface_config_t dev_config = {
        .clock_speed_hz = CONFIG_LTV_RA02_SPI_CLOCK_HZ,
        .mode = 0,
        .spics_io_num = CONFIG_LTV_RA02_NSS_GPIO,
        .queue_size = 1
    };
    ret = spi_bus_add_device(SPI2_HOST, &dev_config, &s_device);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPI device init failed: %s", esp_err_to_name(ret));
        ra02_radio_deinit();
        return ret;
    }

    /* SX127x reset: active low. Allow RTOS scheduling between GPIO changes. */
    vTaskDelay(pdMS_TO_TICKS(10));
    ret = gpio_set_level(CONFIG_LTV_RA02_RESET_GPIO, 0);
    if (ret != ESP_OK) { ra02_radio_deinit(); return ret; }
    vTaskDelay(pdMS_TO_TICKS(10));
    ret = gpio_set_level(CONFIG_LTV_RA02_RESET_GPIO, 1);
    if (ret != ESP_OK) { ra02_radio_deinit(); return ret; }
    vTaskDelay(pdMS_TO_TICKS(10));

    uint8_t tx[2] = {0};
    uint8_t rx[2] = {0};
    ra02_wire_make_read(RA02_SX127X_REG_VERSION, tx);
    spi_transaction_t trans;
    memset(&trans, 0, sizeof(trans));
    trans.length = 16;
    trans.tx_buffer = tx;
    trans.rx_buffer = rx;

    /* Full-duplex read: address and dummy are clocked out while MISO is read. */
    ret = spi_device_polling_transmit(s_device, &trans);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPI transaction failed: %s", esp_err_to_name(ret));
        ra02_radio_deinit();
        return ret;
    }
    *version = rx[1];
    if (!ra02_wire_is_expected_version(*version)) {
        ESP_LOGE(TAG, "Unexpected SX127x RegVersion=0x%02x (expected 0x12)", *version);
        ra02_radio_deinit();
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}
