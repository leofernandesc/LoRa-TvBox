#ifndef LTV_LORA_HAL_H
#define LTV_LORA_HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LTV_LORA_MAX_PAYLOAD_BYTES 255u

typedef enum {
    LTV_RADIO_OK = 0,
    LTV_RADIO_ERR_INVALID_ARG = -1,
    LTV_RADIO_ERR_BUS = -2,
    LTV_RADIO_ERR_CHIP_ID = -3,
    LTV_RADIO_ERR_TIMEOUT = -4,
    LTV_RADIO_ERR_CRC = -5,
    LTV_RADIO_ERR_BUSY = -6,
    LTV_RADIO_ERR_UNSUPPORTED = -7
} ltv_radio_status_t;

typedef enum {
    LTV_BOARD_PRESET_HELTEC_V4 = 0,      /* Primary: ESP32-S3 + SX1262 + FEM (915-928 MHz) */
    LTV_BOARD_PRESET_HELTEC_V3 = 1,      /* ESP32-S3 + SX1262 (915-928 MHz) */
    LTV_BOARD_PRESET_HELTEC_V2 = 2,      /* ESP32 + SX1276 (915-928 MHz) */
    LTV_BOARD_PRESET_ESP32_RA02_433 = 3, /* Bench: ESP32 + RA-02 SX1278 (433 MHz) */
    LTV_BOARD_PRESET_CUSTOM_SX1268 = 4,  /* ESP32/S3 + SX1268 (433 MHz) */
    LTV_BOARD_PRESET_CUSTOM_SX1262 = 5   /* Explicit external board (915 MHz default) */
} ltv_board_preset_t;

typedef enum {
    LTV_CHIP_SX1262 = 0,
    LTV_CHIP_SX1268 = 1,
    LTV_CHIP_SX1276 = 2,
    LTV_CHIP_SX1278 = 3,
    LTV_CHIP_MOCK = 4
} ltv_radio_chip_t;

typedef enum {
    LTV_BAND_915_928 = 0, /* AU915 / ANATEL 915-928 MHz wideband */
    LTV_BAND_433_ISM = 1  /* 433.05-434.79 MHz test bench */
} ltv_rf_band_t;

typedef struct {
    int mosi_gpio;
    int miso_gpio;
    int sck_gpio;
    int nss_gpio;
    int rst_gpio;
    int busy_gpio;    /* SX126x BUSY; -1 on SX127x */
    int dio_irq_gpio; /* DIO1 on SX126x, DIO0 on SX127x */
    int vext_gpio;    /* Heltec Vext power switch (active low on V2/V3/V4); -1 if none */
    int fem_csd_gpio; /* Heltec V4 Front-End Module enable; -1 if none */
    int fem_cps_gpio; /* Heltec V4 Front-End PA gain/TX control; -1 if none */
} ltv_board_pins_t;

typedef struct {
    ltv_board_preset_t preset;
    ltv_radio_chip_t chip;
    ltv_rf_band_t band;
    ltv_board_pins_t pins;
    uint32_t spi_clock_hz;
    bool has_tcxo_dio3;
    uint16_t tcxo_Mv;
    bool dio2_rf_switch;
    int8_t max_tx_power_dbm;
} ltv_board_config_t;

typedef struct {
    uint32_t freq_hz;
    uint16_t bw_khz;          /* 125, 250, or 500 */
    uint8_t sf;               /* 7..12 */
    uint8_t cr_denom;         /* 5 (4/5), 6 (4/6), 7 (4/7), 8 (4/8) */
    int8_t tx_power_dbm;      /* 2..22 dBm */
    uint16_t preamble_len;    /* Default 8 symbols */
    bool explicit_header;     /* True (Explicit Header) */
    bool crc_enabled;         /* True (CRC On) */
    uint8_t sync_word;        /* 0x12 private DTN (or 0x3444/0x1424 mapped on SX126x) */
} ltv_lora_modulation_t;

typedef struct {
    ltv_rf_band_t band;
    uint32_t ctrl_freq_hz;
    uint32_t data_base_freq_hz;
    uint32_t data_channel_step_hz;
    uint8_t data_channel_count;
    ltv_lora_modulation_t discovery_mod;
    ltv_lora_modulation_t burst_fast_mod;   /* Ideal: BW500, SF7, CR4/5 */
    ltv_lora_modulation_t burst_medium_mod; /* Edge:  BW500, SF8, CR4/5 (or BW250 on 433 narrow) */
    ltv_lora_modulation_t burst_robust_mod; /* Far:   BW250/125, SF9, CR4/6 */
} ltv_band_plan_t;

typedef struct {
    bool packet_received;
    bool crc_error;
    uint8_t length;
    int16_t rssi_dbm;
    int8_t snr_db;
} ltv_rx_result_t;

/* Low-level SPI + GPIO bus port so SX126x and SX127x drivers run identically
 * on ESP-IDF hardware and in deterministic host unit tests. */
typedef struct {
    void *ctx;
    int (*spi_transfer)(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len);
    void (*set_nss)(void *ctx, int level);
    void (*set_rst)(void *ctx, int level);
    int (*get_busy)(void *ctx);
    int (*get_irq)(void *ctx);
    void (*set_fem_mode)(void *ctx, bool rx_enable, bool tx_high_power);
    void (*delay_us)(void *ctx, uint32_t us);
    uint64_t (*now_us)(void *ctx);
} ltv_bus_port_t;

typedef struct ltv_radio_hal ltv_radio_hal_t;

struct ltv_radio_hal {
    void *impl;
    ltv_board_config_t board;
    ltv_lora_modulation_t active_mod;

    ltv_radio_status_t (*init)(ltv_radio_hal_t *radio);
    ltv_radio_status_t (*configure)(ltv_radio_hal_t *radio, const ltv_lora_modulation_t *mod);
    ltv_radio_status_t (*cad_check)(ltv_radio_hal_t *radio, bool *channel_busy);
    ltv_radio_status_t (*transmit)(ltv_radio_hal_t *radio, const uint8_t *payload, uint8_t len, uint32_t timeout_ms);
    ltv_radio_status_t (*start_rx_continuous)(ltv_radio_hal_t *radio);
    ltv_radio_status_t (*poll_rx)(ltv_radio_hal_t *radio, uint8_t *buf, size_t buf_cap, ltv_rx_result_t *out);
    ltv_radio_status_t (*standby)(ltv_radio_hal_t *radio);
    ltv_radio_status_t (*sleep)(ltv_radio_hal_t *radio);
};

/* Helpers & Presets */
void ltv_lora_make_board_config(ltv_board_preset_t preset, ltv_board_config_t *out);
void ltv_lora_make_band_plan(ltv_rf_band_t band, bool allow_wideband_433, ltv_band_plan_t *out);
uint32_t ltv_lora_select_data_freq(const ltv_band_plan_t *plan, uint16_t session_hash);
bool ltv_lora_validate_modulation(const ltv_board_config_t *board, const ltv_lora_modulation_t *mod);

/* Exact Semtech LoRa Time-on-Air in microseconds (integer math, 0..255 B) */
uint32_t ltv_lora_time_on_air_us(const ltv_lora_modulation_t *mod, uint8_t payload_len);

/* Driver Constructors */
typedef struct {
    ltv_bus_port_t bus;
    bool initialized;
    bool in_rx;
} ltv_sx126x_ctx_t;

typedef struct {
    ltv_bus_port_t bus;
    bool initialized;
    bool in_rx;
} ltv_sx127x_ctx_t;

ltv_radio_status_t ltv_sx126x_bind(ltv_radio_hal_t *hal, ltv_sx126x_ctx_t *ctx,
                                   const ltv_board_config_t *board, const ltv_bus_port_t *bus);
ltv_radio_status_t ltv_sx127x_bind(ltv_radio_hal_t *hal, ltv_sx127x_ctx_t *ctx,
                                   const ltv_board_config_t *board, const ltv_bus_port_t *bus);

#ifdef __cplusplus
}
#endif

#endif /* LTV_LORA_HAL_H */
