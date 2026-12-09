#include "lora_hal.h"

#ifdef ESP_PLATFORM
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_rom_sys.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

typedef struct {
    spi_device_handle_t spi;
    ltv_board_pins_t pins;
} ltv_esp_bus_hw_t;

static ltv_esp_bus_hw_t g_esp_bus;
/* Single synchronous SPI owner. Padded, aligned internal memory prevents
 * DMA word writes from touching caller stack objects at odd lengths. */
#define LTV_SPI_TRANSFER_CAP 300u
static DMA_ATTR uint8_t g_dma_tx[LTV_SPI_TRANSFER_CAP];
static DMA_ATTR uint8_t g_dma_rx[LTV_SPI_TRANSFER_CAP];

static int esp_spi_transfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    ltv_esp_bus_hw_t *hw = (ltv_esp_bus_hw_t *)ctx;
    if (!tx || !len || len > LTV_SPI_TRANSFER_CAP) return -1;
    size_t padded = (len + 3u) & ~(size_t)3u;
    memset(g_dma_tx, 0, padded);
    memcpy(g_dma_tx, tx, len);
    if (rx) memset(g_dma_rx, 0, padded);
    spi_transaction_t t;
    memset(&t, 0, sizeof(t));
    /* Padding is memory-only: the SX126x receives exactly len bytes. */
    t.length = len * 8u;
    t.rxlength = rx ? len * 8u : 0u;
    t.tx_buffer = g_dma_tx;
    t.rx_buffer = rx ? g_dma_rx : NULL;
    if (spi_device_polling_transmit(hw->spi, &t) != ESP_OK) return -1;
    if (rx) memcpy(rx, g_dma_rx, len);
    return 0;
}

static void esp_set_nss(void *ctx, int level)
{
    ltv_esp_bus_hw_t *hw = (ltv_esp_bus_hw_t *)ctx;
    gpio_set_level((gpio_num_t)hw->pins.nss_gpio, level);
}

static void esp_set_rst(void *ctx, int level)
{
    ltv_esp_bus_hw_t *hw = (ltv_esp_bus_hw_t *)ctx;
    gpio_set_level((gpio_num_t)hw->pins.rst_gpio, level);
}

static int esp_get_busy(void *ctx)
{
    ltv_esp_bus_hw_t *hw = (ltv_esp_bus_hw_t *)ctx;
    return (hw->pins.busy_gpio >= 0) ? gpio_get_level((gpio_num_t)hw->pins.busy_gpio) : 0;
}

static int esp_get_irq(void *ctx)
{
    ltv_esp_bus_hw_t *hw = (ltv_esp_bus_hw_t *)ctx;
    return (hw->pins.dio_irq_gpio >= 0) ? gpio_get_level((gpio_num_t)hw->pins.dio_irq_gpio) : 0;
}

static void esp_set_fem_mode(void *ctx, bool rx_enable, bool tx_high_power)
{
    ltv_esp_bus_hw_t *hw = (ltv_esp_bus_hw_t *)ctx;
    if (hw->pins.fem_csd_gpio >= 0) {
        gpio_set_level((gpio_num_t)hw->pins.fem_csd_gpio, (rx_enable || tx_high_power) ? 1 : 0);
    }
    if (hw->pins.fem_cps_gpio >= 0) {
        gpio_set_level((gpio_num_t)hw->pins.fem_cps_gpio, tx_high_power ? 1 : 0);
    }
}

static void esp_delay_us_cb(void *ctx, uint32_t us)
{
    (void)ctx;
    if (us >= 2000u) {
        vTaskDelay(pdMS_TO_TICKS((us + 999u) / 1000u));
    } else {
        esp_rom_delay_us(us);
    }
}

static uint64_t esp_now_us_cb(void *ctx)
{
    (void)ctx;
    return (uint64_t)esp_timer_get_time();
}

ltv_radio_status_t ltv_esp_init_bus_port(const ltv_board_config_t *board, ltv_bus_port_t *out_bus)
{
    if (!board || !out_bus) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }
    const int pins[] = {board->pins.mosi_gpio, board->pins.miso_gpio,
        board->pins.sck_gpio, board->pins.nss_gpio, board->pins.rst_gpio,
        board->pins.busy_gpio, board->pins.dio_irq_gpio, board->pins.vext_gpio,
        board->pins.fem_csd_gpio, board->pins.fem_cps_gpio};
    for (size_t i = 0; i < sizeof(pins)/sizeof(pins[0]); ++i) {
        if (pins[i] < 0) {
            if (i < 5u) return LTV_RADIO_ERR_INVALID_ARG;
            continue;
        }
        bool output = i == 0u || i == 2u || i == 3u || i == 4u || i >= 7u;
        if (!GPIO_IS_VALID_GPIO(pins[i]) ||
            (output && !GPIO_IS_VALID_OUTPUT_GPIO(pins[i])))
            return LTV_RADIO_ERR_INVALID_ARG;
        for (size_t j = 0; j < i; ++j)
            if (pins[i] == pins[j]) return LTV_RADIO_ERR_INVALID_ARG;
    }
    g_esp_bus.pins = board->pins;

    /* Configure output GPIOs: NSS, RST, optional Vext (active low on Heltec), optional V4 FEM */
    gpio_set_direction((gpio_num_t)board->pins.nss_gpio, GPIO_MODE_OUTPUT);
    gpio_set_level((gpio_num_t)board->pins.nss_gpio, 1);

    gpio_set_direction((gpio_num_t)board->pins.rst_gpio, GPIO_MODE_OUTPUT);
    gpio_set_level((gpio_num_t)board->pins.rst_gpio, 1);

    if (board->pins.vext_gpio >= 0) {
        gpio_set_direction((gpio_num_t)board->pins.vext_gpio, GPIO_MODE_OUTPUT);
        gpio_set_level((gpio_num_t)board->pins.vext_gpio, 0); /* Active-low Vext ON */
    }
    if (board->pins.fem_csd_gpio >= 0) {
        gpio_set_direction((gpio_num_t)board->pins.fem_csd_gpio, GPIO_MODE_OUTPUT);
        gpio_set_level((gpio_num_t)board->pins.fem_csd_gpio, 0); /* Disabled until RX/TX setup */
    }
    if (board->pins.fem_cps_gpio >= 0) {
        gpio_set_direction((gpio_num_t)board->pins.fem_cps_gpio, GPIO_MODE_OUTPUT);
        gpio_set_level((gpio_num_t)board->pins.fem_cps_gpio, 0);
    }
    if (board->pins.busy_gpio >= 0) {
        gpio_set_direction((gpio_num_t)board->pins.busy_gpio, GPIO_MODE_INPUT);
    }
    if (board->pins.dio_irq_gpio >= 0) {
        gpio_set_direction((gpio_num_t)board->pins.dio_irq_gpio, GPIO_MODE_INPUT);
    }

    spi_bus_config_t buscfg = {
        .mosi_io_num = board->pins.mosi_gpio,
        .miso_io_num = board->pins.miso_gpio,
        .sclk_io_num = board->pins.sck_gpio,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 300
    };
    if (spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO) != ESP_OK) {
        return LTV_RADIO_ERR_BUS;
    }

    spi_device_interface_config_t devcfg = {
        .clock_speed_hz = (int)board->spi_clock_hz,
        .mode = 0,
        .spics_io_num = -1, /* Manual NSS for multi-byte SX126x frames */
        .queue_size = 4
    };
    if (spi_bus_add_device(SPI2_HOST, &devcfg, &g_esp_bus.spi) != ESP_OK) {
        return LTV_RADIO_ERR_BUS;
    }

    out_bus->ctx = &g_esp_bus;
    out_bus->spi_transfer = esp_spi_transfer;
    out_bus->set_nss = esp_set_nss;
    out_bus->set_rst = esp_set_rst;
    out_bus->get_busy = esp_get_busy;
    out_bus->get_irq = esp_get_irq;
    out_bus->set_fem_mode = esp_set_fem_mode;
    out_bus->delay_us = esp_delay_us_cb;
    out_bus->now_us = esp_now_us_cb;
    return LTV_RADIO_OK;
}
#else
/* Host build stub */
int ltv_esp_bus_port_host_placeholder = 0;
#endif
