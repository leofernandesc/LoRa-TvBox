#include <inttypes.h>
#include <stdbool.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ra02_wire.h"
#include "sdkconfig.h"

static const char *TAG = "ltv_spi_diag";

typedef enum { KEEP_RESET, DRIVE_RESET_HIGH, RELEASE_RESET } reset_style_t;

typedef struct {
    const char *name;
    int hz;
    reset_style_t reset_style;
    bool inline_data;
    gpio_pull_mode_t miso_pull;
    unsigned samples;
    unsigned period_ms;
} probe_phase_t;

static esp_err_t read_reg(spi_device_handle_t device, uint8_t address,
                          bool inline_data, uint8_t *value)
{
    uint8_t command[2];
    uint8_t response[2] = {0};
    ra02_wire_make_read(address, command);
    spi_transaction_t trans = {.length = 16};
    if (inline_data) {
        trans.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA;
        memcpy(trans.tx_data, command, sizeof(command));
    } else {
        trans.tx_buffer = command;
        trans.rx_buffer = response;
    }
    const esp_err_t result = spi_device_polling_transmit(device, &trans);
    if (result == ESP_OK) *value = inline_data ? trans.rx_data[1] : response[1];
    return result;
}

static esp_err_t reset_radio(reset_style_t style, int64_t *release_us)
{
    if (style == KEEP_RESET) return ESP_OK;
    const gpio_num_t pin = CONFIG_LTV_RA02_RESET_GPIO;
    esp_err_t ret = gpio_set_level(pin, 0);
    if (ret == ESP_OK) ret = gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    if (ret != ESP_OK) return ret;
    const int64_t low_us = esp_timer_get_time();
    vTaskDelay(pdMS_TO_TICKS(10) + 1);
    if (style == DRIVE_RESET_HIGH) {
        ret = gpio_set_level(pin, 1);
    } else {
        ret = gpio_set_direction(pin, GPIO_MODE_INPUT);
    }
    *release_us = esp_timer_get_time();
    if (ret != ESP_OK) return ret;
    ESP_LOGI(TAG, "RESET style=%s low_us=%" PRId64,
             style == DRIVE_RESET_HIGH ? "driven_high" : "released", *release_us - low_us);
    vTaskDelay(pdMS_TO_TICKS(10) + (style == RELEASE_RESET ? 1 : 0));
    return ESP_OK;
}

static esp_err_t run_phase(const probe_phase_t *phase)
{
    const uint8_t addresses[] = {0x42, 0x01, 0x06, 0x07, 0x08, 0x0b};
    /* FSK standby (0x01) with LowFrequencyModeOn set (0x08). */
    const uint8_t defaults[] = {0x12, 0x09, 0x6c, 0x80, 0x00, 0x2b};
    const spi_device_interface_config_t config = {
        .clock_speed_hz = phase->hz,
        .mode = 0,
        .spics_io_num = CONFIG_LTV_RA02_NSS_GPIO,
        .queue_size = 1
    };
    spi_device_handle_t device;
    esp_err_t ret = spi_bus_add_device(SPI2_HOST, &config, &device);
    if (ret != ESP_OK) return ret;
    ret = gpio_set_pull_mode(CONFIG_LTV_RA02_MISO_GPIO, phase->miso_pull);
    if (ret != ESP_OK) goto cleanup;
    int actual_khz = 0;
    ret = spi_device_get_actual_freq(device, &actual_khz);
    if (ret != ESP_OK) goto cleanup;
    ESP_LOGI(TAG, "PHASE %s spi_khz=%d samples=%u period_ms=%u inline=%d",
             phase->name, actual_khz, phase->samples, phase->period_ms, phase->inline_data);
    int64_t release_us = 0;
    ret = reset_radio(phase->reset_style, &release_us);
    if (ret != ESP_OK) goto cleanup;

    unsigned complete = 0, version_ok = 0, reset_defaults = 0;
    unsigned zeros = 0, ones = 0, io_errors = 0;
    uint8_t last[sizeof(addresses)] = {0};
    bool have_last = false;
    const int64_t start = esp_timer_get_time();
    TickType_t next_tick = xTaskGetTickCount();
    for (unsigned sample = 0; sample < phase->samples; ++sample) {
        uint8_t values[sizeof(addresses)] = {0};
        esp_err_t read_result = ESP_OK;
        const int64_t first_read_us = esp_timer_get_time();
        for (unsigned reg = 0; reg < sizeof(addresses); ++reg) {
            read_result = read_reg(device, addresses[reg], phase->inline_data, &values[reg]);
            if (read_result != ESP_OK) break;
        }
        if (read_result != ESP_OK) {
            if (++io_errors <= 3u) {
                ESP_LOGE(TAG, "%s sample=%u SPI: %s", phase->name, sample,
                         esp_err_to_name(read_result));
            }
        } else {
            ++complete;
            version_ok += values[0] == 0x12u;
            zeros += values[0] == 0x00u;
            ones += values[0] == 0xffu;
            reset_defaults += memcmp(values, defaults, sizeof(values)) == 0;
            if (sample < 3u || sample % 100u == 0u ||
                (!have_last || (sample < 20u && memcmp(last, values, sizeof(values)) != 0))) {
                ESP_LOGI(TAG, "%s sample=%u t_ms=%" PRId64 " after_reset_us=%" PRId64
                         " RegVersion=%02x RegOpMode=%02x FRF=%02x%02x%02x RegOcp=%02x",
                         phase->name, sample, (first_read_us - start) / 1000,
                         release_us ? first_read_us - release_us : -1,
                         values[0], values[1], values[2], values[3], values[4], values[5]);
            }
            memcpy(last, values, sizeof(last));
            have_last = true;
        }
        xTaskDelayUntil(&next_tick, pdMS_TO_TICKS(phase->period_ms));
    }
    ESP_LOGI(TAG, "SUMMARY %s sets=%u elapsed_ms=%" PRId64
             " version_12=%u zero=%u ff=%u other=%u reset_defaults=%u spi_errors=%u",
             phase->name, phase->samples, (esp_timer_get_time() - start) / 1000,
             version_ok, zeros, ones, complete - version_ok - zeros - ones, reset_defaults, io_errors);

cleanup:
    const esp_err_t remove_result = spi_bus_remove_device(device);
    return ret == ESP_OK ? remove_result : ret;
}

void ltv_spi_diagnostic_run(void)
{
    const int baseline_hz = CONFIG_LTV_RA02_SPI_CLOCK_HZ;
    const probe_phase_t phases[] = {
        {"before_reset", baseline_hz, KEEP_RESET, false, GPIO_FLOATING, 20, 50},
        {"driven_reset", baseline_hz, DRIVE_RESET_HIGH, false, GPIO_FLOATING, 100, 100},
        {"inline", baseline_hz, KEEP_RESET, true, GPIO_FLOATING, 100, 50},
        {"slow", 100000, KEEP_RESET, false, GPIO_FLOATING, 100, 50},
        {"released_reset", baseline_hz, RELEASE_RESET, false, GPIO_FLOATING, 100, 50},
        {"miso_pull_up", baseline_hz, KEEP_RESET, false, GPIO_PULLUP_ONLY, 20, 50},
        {"miso_pull_down", baseline_hz, KEEP_RESET, false, GPIO_PULLDOWN_ONLY, 20, 50},
        {"long_observation", baseline_hz, KEEP_RESET, false, GPIO_FLOATING, 1800, 100},
    };
    ESP_LOGI(TAG, "2B.2J node_id=%d READ ONLY RF TX DISABLED", CONFIG_LTV_NODE_ID);
    ESP_ERROR_CHECK(gpio_set_direction(CONFIG_LTV_RA02_RESET_GPIO, GPIO_MODE_INPUT));
    ESP_ERROR_CHECK(gpio_set_pull_mode(CONFIG_LTV_RA02_RESET_GPIO, GPIO_FLOATING));
    const spi_bus_config_t bus = {
        .mosi_io_num = CONFIG_LTV_RA02_MOSI_GPIO,
        .miso_io_num = CONFIG_LTV_RA02_MISO_GPIO,
        .sclk_io_num = CONFIG_LTV_RA02_SCK_GPIO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 24
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_DISABLED));
    for (unsigned phase = 0; phase < sizeof(phases) / sizeof(phases[0]); ++phase) {
        const esp_err_t ret = run_phase(&phases[phase]);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Stopped in %s: %s", phases[phase].name, esp_err_to_name(ret));
            break;
        }
    }
    ESP_ERROR_CHECK(gpio_set_pull_mode(CONFIG_LTV_RA02_MISO_GPIO, GPIO_FLOATING));
    ESP_ERROR_CHECK(spi_bus_free(SPI2_HOST));
    ESP_LOGI(TAG, "DIAGNOSTIC END RF TX DISABLED");
}
