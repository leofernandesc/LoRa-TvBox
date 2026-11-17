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
#include "ra02_rx_profile.h"
#include "ra02_rx_frame.h"
#include "ra02_tx_stage.h"
#include "ra02_manual_tx.h"

static const char *TAG = "ra02_radio";
static spi_device_handle_t s_device;
static bool s_bus_initialized;
static bool s_probe_ok;
static bool s_lora_standby;
static bool s_rx_configured;
static bool s_rx_active;
static bool s_tx_fifo_staged;
static bool s_tx_active;


static esp_err_t ra02_read_reg(uint8_t reg, uint8_t *value)
{
    if (value == NULL) return ESP_ERR_INVALID_ARG;
    if (s_device == NULL) return ESP_ERR_INVALID_STATE;
    uint8_t tx[2] = {0};
    uint8_t rx[2] = {0};
    ra02_wire_make_read(reg, tx);
    spi_transaction_t trans = {0};
    trans.length = 16;
    trans.tx_buffer = tx;
    trans.rx_buffer = rx;
    esp_err_t ret = spi_device_polling_transmit(s_device, &trans);
    if (ret == ESP_OK) *value = rx[1];
    return ret;
}

/* Safe RegOpMode writes are limited to sleep, standby, and continuous RX. */
static esp_err_t ra02_write_checked_mode(uint8_t mode)
{
    if (s_device == NULL) return ESP_ERR_INVALID_STATE;
    if (!ra02_wire_is_safe_mode_write(RA02_SX127X_REG_OP_MODE, mode)) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    uint8_t tx[2] = {0};
    ra02_wire_make_write(RA02_SX127X_REG_OP_MODE, mode, tx);
    spi_transaction_t trans = {0};
    trans.length = 16;
    trans.tx_buffer = tx;
    esp_err_t ret = spi_device_polling_transmit(s_device, &trans);
    if (ret != ESP_OK) return ret;
    vTaskDelay(pdMS_TO_TICKS(10));
    uint8_t actual = 0;
    ret = ra02_read_reg(RA02_SX127X_REG_OP_MODE, &actual);
    if (ret != ESP_OK) return ret;
    if (!ra02_wire_matches_mode(actual, mode)) {
        ESP_LOGE(TAG, "RegOpMode mismatch: requested=0x%02x read=0x%02x", mode, actual);
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

void ra02_radio_deinit(void)
{
    if ((s_rx_active || s_tx_active) && s_device != NULL) {
        esp_err_t r = ra02_write_checked_mode(RA02_SX127X_LORA_STDBY);
        if (r != ESP_OK) {
            ESP_LOGW(TAG, "Could not leave RX before SPI cleanup: %s", esp_err_to_name(r));
        }
    }
    s_rx_active = false;
    s_rx_configured = false;
    s_tx_fifo_staged = false;
    s_tx_active = false;
    s_lora_standby = false;
    s_probe_ok = false;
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

/* SPI setup and initial RegVersion probe; there is no TX/PA control path. */
esp_err_t ra02_radio_probe(uint8_t *version)
{
    if (version == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *version = 0;
    s_probe_ok = false;
    s_lora_standby = false;
    s_rx_configured = false;
    s_rx_active = false;
    s_tx_fifo_staged = false;
    s_tx_active = false;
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
        .max_transfer_sz = 24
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
    s_probe_ok = true;
    return ESP_OK;
}

esp_err_t ra02_radio_enter_lora_standby(uint8_t *op_mode)
{
    if (op_mode == NULL) return ESP_ERR_INVALID_ARG;
    *op_mode = 0;
    if (!s_probe_ok || s_device == NULL) return ESP_ERR_INVALID_STATE;

    if (s_lora_standby) {
        esp_err_t ret = ra02_read_reg(RA02_SX127X_REG_OP_MODE, op_mode);
        if (ret != ESP_OK) return ret;
        return ra02_wire_matches_mode(*op_mode, RA02_SX127X_LORA_STDBY) ?
               ESP_OK : ESP_ERR_INVALID_RESPONSE;
    }
    uint8_t original = 0;
    esp_err_t ret = ra02_read_reg(RA02_SX127X_REG_OP_MODE, &original);
    if (ret != ESP_OK) return ret;

    /* After hardware reset SX127x should be in FSK standby. */
    if ((original & 0x87u) != 0x01u) {
        ESP_LOGE(TAG, "Unexpected post-reset mode: 0x%02x", original);
        return ESP_ERR_INVALID_STATE;
    }

    const uint8_t sequence[] = {
        RA02_SX127X_FSK_SLEEP,
        RA02_SX127X_LORA_SLEEP,
        RA02_SX127X_LORA_STDBY
    };
    for (size_t i = 0; i < sizeof(sequence); ++i) {
        ret = ra02_write_checked_mode(sequence[i]);
        if (ret != ESP_OK) return ret;
    }
    ret = ra02_read_reg(RA02_SX127X_REG_OP_MODE, op_mode);
    if (ret != ESP_OK) return ret;
    if (!ra02_wire_matches_mode(*op_mode, RA02_SX127X_LORA_STDBY)) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    s_lora_standby = true;
    return ESP_OK;
}

esp_err_t ra02_radio_read_status(ra02_radio_status_t *status)
{
    if (status == NULL) return ESP_ERR_INVALID_ARG;
    memset(status, 0, sizeof(*status));
    if (!s_lora_standby || s_device == NULL) return ESP_ERR_INVALID_STATE;

    esp_err_t ret = ra02_read_reg(RA02_SX127X_REG_VERSION, &status->version);
    if (ret != ESP_OK) return ret;
    if (!ra02_wire_is_expected_version(status->version)) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    ret = ra02_read_reg(RA02_SX127X_REG_OP_MODE, &status->op_mode);
    if (ret != ESP_OK) return ret;
    const uint8_t expected_mode = s_rx_active ?
        RA02_SX127X_LORA_RXCONT : RA02_SX127X_LORA_STDBY;
    if (!ra02_wire_matches_mode(status->op_mode, expected_mode)) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    ret = ra02_read_reg(RA02_SX127X_REG_IRQ_FLAGS, &status->irq_flags);
    if (ret != ESP_OK) return ret;
    ret = ra02_read_reg(RA02_SX127X_REG_DIO_MAPPING1, &status->dio_mapping1);
    if (ret != ESP_OK) return ret;
    status->dio0_level = gpio_get_level(CONFIG_LTV_RA02_DIO0_GPIO);
    return ESP_OK;
}

/* RX-only programming, with an explicit, finite register whitelist. */
static esp_err_t ra02_write_rx_reg(uint8_t reg, uint8_t value)
{
    if (s_device == NULL || !s_lora_standby || s_rx_active) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!ra02_rx_profile_register_allowed(reg)) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    uint8_t tx[2] = {0};
    ra02_wire_make_write(reg, value, tx);
    spi_transaction_t trans = {0};
    trans.length = 16;
    trans.tx_buffer = tx;
    esp_err_t ret = spi_device_polling_transmit(s_device, &trans);
    if (ret != ESP_OK) return ret;

    uint8_t observed = 0;
    ret = ra02_read_reg(reg, &observed);
    if (ret != ESP_OK) return ret;
    if (observed != value) {
        ESP_LOGE(TAG, "RX register 0x%02x: wrote 0x%02x, read 0x%02x",
                 reg, value, observed);
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

esp_err_t ra02_radio_prepare_receive(uint32_t *center_hz)
{
    if (center_hz == NULL) return ESP_ERR_INVALID_ARG;
    *center_hz = 0;
    if (!s_probe_ok || !s_lora_standby || s_device == NULL ||
        s_rx_active || s_rx_configured) {
        return ESP_ERR_INVALID_STATE;
    }

    ra02_rx_profile_t profile = {0};
    if (!ra02_rx_profile_make(RA02_BENCH_CENTER_HZ, &profile)) {
        return ESP_ERR_INVALID_ARG;
    }

    static const uint8_t registers[] = {
        0x06u, 0x07u, 0x08u, /* 433.92 MHz nominal FRF */
        0x0fu,             /* RX FIFO base = 0 */
        0x1du, 0x1eu, 0x26u,
        0x20u, 0x21u,
        0x23u,             /* max received payload */
        0x39u,             /* public syncword */
        0x40u              /* DIO0 = RxDone */
    };
    const uint8_t values[] = {
        profile.frf[0], profile.frf[1], profile.frf[2],
        0x00u,
        profile.modem_config_1, profile.modem_config_2, profile.modem_config_3,
        profile.preamble_msb, profile.preamble_lsb,
        profile.max_payload,
        profile.sync_word,
        0x00u
    };
    for (size_t i = 0; i < sizeof(registers); ++i) {
        esp_err_t ret = ra02_write_rx_reg(registers[i], values[i]);
        if (ret != ESP_OK) return ret;
    }

    s_rx_configured = true;
    *center_hz = profile.center_hz;
    return ESP_OK;
}

esp_err_t ra02_radio_start_receive(void)
{
    if (!s_rx_configured || !s_lora_standby || s_device == NULL ||
        s_rx_active) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Clear stale LoRa IRQs; W1C register is intentionally separate from
     * the normal config-write whitelist. RX is started only after setup. */
    uint8_t tx[2] = {0};
    ra02_wire_make_write(RA02_SX127X_REG_IRQ_FLAGS, 0xffu, tx);
    spi_transaction_t trans = {0};
    trans.length = 16;
    trans.tx_buffer = tx;
    esp_err_t ret = spi_device_polling_transmit(s_device, &trans);
    if (ret != ESP_OK) return ret;

    /* Treat the transition as possibly active before issuing it. If the
     * register write reaches the radio but its readback fails, deinit must
     * still attempt to restore standby before releasing SPI. */
    s_rx_active = true;
    ret = ra02_write_checked_mode(RA02_SX127X_LORA_RXCONT);
    return ret;
}

esp_err_t ra02_radio_stop_receive(void)
{
    if (!s_rx_active || !s_lora_standby || s_device == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t ret = ra02_write_checked_mode(RA02_SX127X_LORA_STDBY);
    if (ret == ESP_OK) {
        s_rx_active = false;
    }
    return ret;
}

/* Poll SX127x RX IRQ and, for CRC-valid frames, read the exact FIFO length.
 * Never writes PA, TX FIFO, TX base, or a TX operating mode.
 * Called from a single task only; interrupt-driven RX is a later stage.
 */
static esp_err_t ra02_clear_rx_irq(uint8_t flags)
{
    const uint8_t allowed = 0xf0u; /* RxTimeout, RxDone, CRC error, ValidHeader */
    const uint8_t mask = (uint8_t)(flags & allowed);
    if (!s_rx_active || s_device == NULL) return ESP_ERR_INVALID_STATE;
    if (mask == 0u) return ESP_OK;
    uint8_t tx[2];
    ra02_wire_make_write(RA02_SX127X_REG_IRQ_FLAGS, mask, tx);
    spi_transaction_t trans = {0};
    trans.length = 16;
    trans.tx_buffer = tx;
    return spi_device_polling_transmit(s_device, &trans);
}

static esp_err_t ra02_set_rx_fifo_pointer(uint8_t address)
{
    if (!s_rx_active || s_device == NULL) return ESP_ERR_INVALID_STATE;
    uint8_t tx[2];
    ra02_wire_make_write(0x0du, address, tx); /* RegFifoAddrPtr only */
    spi_transaction_t trans = {0};
    trans.length = 16;
    trans.tx_buffer = tx;
    esp_err_t ret = spi_device_polling_transmit(s_device, &trans);
    if (ret != ESP_OK) return ret;
    uint8_t observed = 0;
    ret = ra02_read_reg(0x0du, &observed);
    if (ret != ESP_OK) return ret;
    return observed == address ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

static esp_err_t ra02_fifo_read_bytes(uint8_t *buffer, size_t length)
{
    if (!s_rx_active || s_device == NULL || buffer == NULL ||
        length == 0u || length > RA02_RX_FRAME_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    for (size_t offset = 0; offset < length;) {
        const size_t remaining = length - offset;
        const size_t chunk = remaining > 16u ? 16u : remaining;
        /* Max transaction is 17 bytes, no DMA or heap allocation. Each read
         * advances SX127x's internal FIFO address across SPI transactions. */
        uint8_t tx[17] = {0};
        uint8_t rx[17] = {0};
        tx[0] = 0x00u; /* RegFifo, read bit cleared */
        spi_transaction_t trans = {0};
        trans.length = (chunk + 1u) * 8u;
        trans.tx_buffer = tx;
        trans.rx_buffer = rx;
        esp_err_t ret = spi_device_polling_transmit(s_device, &trans);
        if (ret != ESP_OK) return ret;
        memcpy(buffer + offset, rx + 1u, chunk);
        offset += chunk;
    }
    return ESP_OK;
}

esp_err_t ra02_radio_poll_frame(uint8_t *buffer, size_t capacity,
                                ra02_radio_rx_event_t *event)
{
    if (event == NULL || buffer == NULL || capacity == 0u ||
        capacity > RA02_RX_FRAME_MAX) return ESP_ERR_INVALID_ARG;
    memset(event, 0, sizeof(*event));
    event->kind = RA02_RX_NO_EVENT;
    if (!s_probe_ok || !s_rx_active || s_device == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t irq = 0;
    esp_err_t ret = ra02_read_reg(RA02_SX127X_REG_IRQ_FLAGS, &irq);
    if (ret != ESP_OK) return ret;
    event->irq = irq;
    if ((irq & 0x08u) != 0u) { /* Unexpected TxDone in an RX-only build */
        ESP_LOGE(TAG, "Unexpected TxDone IRQ in RX-only firmware: 0x%02x", irq);
        return ESP_ERR_INVALID_STATE;
    }
    if ((irq & (RA02_RX_IRQ_DONE | RA02_RX_IRQ_CRC_ERROR |
                RA02_RX_IRQ_TIMEOUT)) == 0u) return ESP_OK;

    uint8_t payload_length = 0;
    bool crc_present = false;
    if ((irq & RA02_RX_IRQ_DONE) != 0u &&
        (irq & RA02_RX_IRQ_CRC_ERROR) == 0u) {
        uint8_t hop_channel = 0;
        ret = ra02_read_reg(0x1cu, &hop_channel); /* RegHopChannel */
        if (ret != ESP_OK) return ret;
        /* In explicit-header mode the receiver uses the CRC bit in the header. */
        crc_present = (hop_channel & 0x40u) != 0u;
        if (crc_present) {
            ret = ra02_read_reg(0x13u, &payload_length); /* RegRxNbBytes */
            if (ret != ESP_OK) return ret;
        }
    }
    event->kind = ra02_rx_classify(irq, payload_length, capacity, crc_present);
    if (event->kind != RA02_RX_FRAME) {
        return ra02_clear_rx_irq(irq);
    }

    uint8_t fifo_addr = 0, raw_snr = 0, raw_rssi = 0;
    ret = ra02_read_reg(0x10u, &fifo_addr); /* RegFifoRxCurrentAddr */
    if (ret != ESP_OK) return ret;
    ret = ra02_read_reg(0x19u, &raw_snr);  /* RegPktSnrValue */
    if (ret != ESP_OK) return ret;
    ret = ra02_read_reg(0x1au, &raw_rssi); /* RegPktRssiValue */
    if (ret != ESP_OK) return ret;
    ret = ra02_set_rx_fifo_pointer(fifo_addr);
    if (ret != ESP_OK) return ret;
    ret = ra02_fifo_read_bytes(buffer, payload_length);
    if (ret != ESP_OK) return ret;
    event->length = payload_length;
    event->snr_q4 = ra02_rx_snr_q4(raw_snr);
    event->rssi_q4 = ra02_rx_rssi_q4(raw_rssi, raw_snr);
    return ra02_clear_rx_irq(irq);
}

/* Stage one test frame into TX FIFO, then verify by SPI readback.
 * PA and RegOpMode are NEVER written; this cannot transmit RF.
 */
static esp_err_t ra02_stage_config_write(uint8_t reg, uint8_t value)
{
    if (s_device == NULL || s_rx_active ||
        !ra02_tx_stage_config_write_allowed(reg, value)) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    uint8_t tx[2] = {0};
    ra02_wire_make_write(reg, value, tx);
    spi_transaction_t tr = {0};
    tr.length = 16;
    tr.tx_buffer = tx;
    esp_err_t ret = spi_device_polling_transmit(s_device, &tr);
    if (ret != ESP_OK) return ret;
    uint8_t observed = 0;
    ret = ra02_read_reg(reg, &observed);
    if (ret != ESP_OK) return ret;
    if (observed != value) {
        ESP_LOGE(TAG, "FIFO staging config mismatch reg=0x%02x write=0x%02x read=0x%02x",
                 reg, value, observed);
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

esp_err_t ra02_radio_stage_tx_fifo(const uint8_t *frame, size_t frame_size,
                                   size_t *verified_bytes)
{
    if (verified_bytes == NULL || frame == NULL ||
        frame_size < RA02_TX_STAGE_MIN_BYTES ||
        frame_size > RA02_TX_STAGE_MAX_BYTES) {
        return ESP_ERR_INVALID_ARG;
    }
    *verified_bytes = 0u;
    if (!s_probe_ok || !s_lora_standby || !s_rx_configured ||
        s_rx_active || s_device == NULL || s_tx_fifo_staged) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t mode = 0u;
    esp_err_t ret = ra02_read_reg(RA02_SX127X_REG_OP_MODE, &mode);
    if (ret != ESP_OK) return ret;
    if (!ra02_wire_matches_mode(mode, RA02_SX127X_LORA_STDBY)) {
        return ESP_ERR_INVALID_STATE;
    }

    /* RX base remains 0x00; TX staging area begins at 0x80. */
    ret = ra02_stage_config_write(0x0eu, RA02_TX_STAGE_BASE);
    if (ret != ESP_OK) return ret;
    ret = ra02_stage_config_write(0x0du, RA02_TX_STAGE_BASE);
    if (ret != ESP_OK) return ret;

    for (size_t pos = 0u; pos < frame_size;) {
        uint8_t tx[RA02_TX_STAGE_SPI_BYTES] = {0};
        const size_t n = ra02_tx_stage_write_burst(frame, frame_size, pos, tx);
        if (n < 2u || n > sizeof(tx)) return ESP_ERR_INVALID_ARG;
        spi_transaction_t tr = {0};
        tr.length = n * 8u;
        tr.tx_buffer = tx;
        ret = spi_device_polling_transmit(s_device, &tr);
        if (ret != ESP_OK) return ret;
        pos += n - 1u;
    }

    /* Rewind FIFO pointer, check the physical FIFO contents chunk by chunk. */
    ret = ra02_stage_config_write(0x0du, RA02_TX_STAGE_BASE);
    if (ret != ESP_OK) return ret;
    for (size_t pos = 0u; pos < frame_size;) {
        const size_t remaining = frame_size - pos;
        const size_t n = remaining > RA02_TX_STAGE_CHUNK_BYTES ?
                         RA02_TX_STAGE_CHUNK_BYTES : remaining;
        uint8_t tx[RA02_TX_STAGE_SPI_BYTES] = {0};
        uint8_t rx[RA02_TX_STAGE_SPI_BYTES] = {0};
        tx[0] = 0x00u; /* RegFifo read: SPI write bit = 0 */
        spi_transaction_t tr = {0};
        tr.length = (n + 1u) * 8u;
        tr.tx_buffer = tx;
        tr.rx_buffer = rx;
        ret = spi_device_polling_transmit(s_device, &tr);
        if (ret != ESP_OK) return ret;
        if (memcmp(rx + 1u, frame + pos, n) != 0) {
            ESP_LOGE(TAG, "TX FIFO readback mismatch at offset %u", (unsigned)pos);
            return ESP_ERR_INVALID_RESPONSE;
        }
        pos += n;
    }

    /* Payload length is committed only after byte-for-byte verification. */
    ret = ra02_stage_config_write(0x22u, (uint8_t)frame_size);
    if (ret != ESP_OK) return ret;
    ret = ra02_read_reg(RA02_SX127X_REG_OP_MODE, &mode);
    if (ret != ESP_OK) return ret;
    if (!ra02_wire_matches_mode(mode, RA02_SX127X_LORA_STDBY)) {
        ESP_LOGE(TAG, "Unexpected mode after FIFO staging: 0x%02x", mode);
        return ESP_ERR_INVALID_STATE;
    }
    s_tx_fifo_staged = true;
    *verified_bytes = frame_size;
    return ESP_OK;
}

#if defined(CONFIG_LTV_MANUAL_RF_PING)
/* Deliberately bypass the default RX-only whitelist in THIS opt-in build,
 * for this one exact low-power setting and TxDone DIO mapping only. */
static esp_err_t ra02_manual_reg_write(uint8_t reg, uint8_t value)
{
    if (s_device == NULL) return ESP_ERR_INVALID_STATE;
    uint8_t tx[2];
    ra02_wire_make_write(reg, value, tx);
    spi_transaction_t tr = {0};
    tr.length = 16;
    tr.tx_buffer = tx;
    esp_err_t ret = spi_device_polling_transmit(s_device, &tr);
    if (ret != ESP_OK) return ret;
    if (reg == RA02_SX127X_REG_OP_MODE) {
        /* RegOpMode is a mode request; an immediate NODE_A read after the TX
         * request observed the previous standby value (0x89).
         * Match the existing 10 ms settle interval used by checked safe-mode
         * transitions before verifying this one manual TX mode request. */
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    uint8_t check = 0u;
    ret = ra02_read_reg(reg, &check);
    if (ret != ESP_OK) return ret;
    const bool matches = reg == RA02_SX127X_REG_OP_MODE ?
                         ra02_wire_matches_mode(check, value) : check == value;
    if (!matches) {
        ESP_LOGE(TAG,
                 "Manual register readback mismatch: reg=0x%02x requested=0x%02x read=0x%02x",
                 reg, value, check);
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

esp_err_t ra02_radio_manual_tx_begin(void)
{
    if (!s_probe_ok || !s_lora_standby || !s_rx_configured ||
        s_rx_active || s_tx_active || !s_tx_fifo_staged || s_device == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t mode = 0u;
    uint8_t pa_dac = 0u;
    esp_err_t ret = ra02_read_reg(RA02_SX127X_REG_OP_MODE, &mode);
    if (ret != ESP_OK) return ret;
    if (!ra02_wire_matches_mode(mode, RA02_SX127X_LORA_STDBY)) {
        return ESP_ERR_INVALID_STATE;
    }
    ret = ra02_read_reg(0x4du, &pa_dac); /* RegPaDac */
    if (ret != ESP_OK) return ret;
    if (!ra02_manual_tx_is_low_power_config(RA02_MANUAL_TX_PA_CONFIG, pa_dac)) {
        ESP_LOGE(TAG, "Manual TX refused: RegPaDac=0x%02x", pa_dac);
        return ESP_ERR_INVALID_STATE;
    }
    ret = ra02_manual_reg_write(0x09u, RA02_MANUAL_TX_PA_CONFIG); /* +2 dBm nominal */
    if (ret != ESP_OK) return ret;
    ret = ra02_manual_reg_write(0x40u, RA02_MANUAL_TX_DIO0_DONE);
    if (ret != ESP_OK) return ret;
    ret = ra02_stage_config_write(0x0du, RA02_TX_STAGE_BASE); /* Rewind after readback */
    if (ret != ESP_OK) return ret;
    /* Clear all stale flags BEFORE entering TX: stale TxDone is not completion. */
    uint8_t tx[2];
    ra02_wire_make_write(RA02_SX127X_REG_IRQ_FLAGS, 0xffu, tx);
    spi_transaction_t tr = {0};
    tr.length = 16;
    tr.tx_buffer = tx;
    ret = spi_device_polling_transmit(s_device, &tr);
    if (ret != ESP_OK) return ret;

    /* Mark as potentially transmitting before the SPI mode write. */
    s_tx_active = true;
    ret = ra02_manual_reg_write(RA02_SX127X_REG_OP_MODE, RA02_MANUAL_TX_OP_MODE);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Manual TX start failed, restoring standby");
        (void)ra02_radio_manual_tx_stop();
    }
    return ret;
}

esp_err_t ra02_radio_manual_tx_poll(bool *done)
{
    if (done == NULL) return ESP_ERR_INVALID_ARG;
    *done = false;
    if (!s_tx_active || s_device == NULL) return ESP_ERR_INVALID_STATE;
    uint8_t flags = 0u;
    const esp_err_t ret = ra02_read_reg(RA02_SX127X_REG_IRQ_FLAGS, &flags);
    if (ret == ESP_OK) *done = ra02_manual_tx_irq_done(flags);
    return ret;
}

esp_err_t ra02_radio_manual_tx_stop(void)
{
    if (!s_lora_standby || s_device == NULL) return ESP_ERR_INVALID_STATE;
    /* The first action is ALWAYS to leave TX; failures remain visible to caller. */
    esp_err_t ret = ra02_write_checked_mode(RA02_SX127X_LORA_STDBY);
    if (ret != ESP_OK) return ret;
    s_tx_active = false;
    s_tx_fifo_staged = false;
    ret = ra02_manual_reg_write(0x40u, 0x00u); /* DIO0 returns to RxDone */
    if (ret != ESP_OK) return ret;
    uint8_t tx[2];
    ra02_wire_make_write(RA02_SX127X_REG_IRQ_FLAGS, 0xffu, tx);
    spi_transaction_t tr = {0};
    tr.length = 16;
    tr.tx_buffer = tx;
    return spi_device_polling_transmit(s_device, &tr);
}
#endif
