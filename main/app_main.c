#include <stdio.h>
#include <string.h>

#include "dtn_session_fsm.h"
#include "lora_hal.h"
#include "telemetry_codec.h"
#include "tvbox_bridge.h"
#include "tvbox_persistence.h"

#ifdef ESP_PLATFORM
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "sdkconfig.h"
#if defined(CONFIG_LTV_BENCH_USB_SESSION)
#if defined(CONFIG_LTV_BENCH_AUTH_V4)
#include "auth_rf_bench.h"
#else
#include "manual_rf_bench.h"
#endif
#endif

static const char *TAG = "lora_tvbox_dtn";

extern ltv_radio_status_t ltv_esp_init_bus_port(const ltv_board_config_t *board, ltv_bus_port_t *out_bus);

static ltv_board_preset_t selected_preset_from_kconfig(void)
{
#if defined(CONFIG_LTV_BOARD_HELTEC_V4)
    return LTV_BOARD_PRESET_HELTEC_V4;
#elif defined(CONFIG_LTV_BOARD_HELTEC_V3)
    return LTV_BOARD_PRESET_HELTEC_V3;
#elif defined(CONFIG_LTV_BOARD_HELTEC_V2)
    return LTV_BOARD_PRESET_HELTEC_V2;
#elif defined(CONFIG_LTV_BOARD_ESP32_RA02_433)
    return LTV_BOARD_PRESET_ESP32_RA02_433;
#elif defined(CONFIG_LTV_BOARD_CUSTOM_SX126X)
#if defined(CONFIG_LTV_CUSTOM_SX1268)
    return LTV_BOARD_PRESET_CUSTOM_SX1268;
#else
    return LTV_BOARD_PRESET_CUSTOM_SX1262;
#endif
#else
    return LTV_BOARD_PRESET_HELTEC_V4;
#endif
}

static ltv_radio_hal_t g_radio;
static ltv_sx126x_ctx_t g_sx126x;
static ltv_sx127x_ctx_t g_sx127x;
static ltv_bundle_store_t g_store;
#if !defined(CONFIG_LTV_BENCH_AUTH_V4)
static ltv_dtn_node_t g_dtn_node;
static ltv_tvb_persist_t g_persistence;
#endif

#if !defined(CONFIG_LTV_EXPERIMENTAL_RF_TX) && !defined(CONFIG_LTV_BENCH_USB_SESSION)
static ltv_radio_status_t rf_tx_locked(ltv_radio_hal_t *radio, const uint8_t *payload,
                                     uint8_t len, uint32_t timeout_ms)
{
    (void)radio; (void)payload; (void)len; (void)timeout_ms;
    return LTV_RADIO_ERR_UNSUPPORTED;
}
#endif

#if !defined(CONFIG_LTV_BENCH_AUTH_V4)
static esp_err_t init_tvbox_uart(void)
{
    const uart_config_t uart_cfg = {
        .baud_rate = CONFIG_LTV_TVBOX_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t err = uart_driver_install((uart_port_t)CONFIG_LTV_TVBOX_UART_PORT, 2048, 2048, 0, NULL, 0);
    if (err != ESP_OK) return err;
    err = uart_param_config((uart_port_t)CONFIG_LTV_TVBOX_UART_PORT, &uart_cfg);
    if (err != ESP_OK) return err;
    return uart_set_pin((uart_port_t)CONFIG_LTV_TVBOX_UART_PORT,
                       CONFIG_LTV_TVBOX_UART_TX_GPIO,
                       CONFIG_LTV_TVBOX_UART_RX_GPIO,
                       UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
}

#endif /* !AUTH bench */

#if !defined(CONFIG_LTV_BENCH_USB_SESSION)
static void poll_tvbox_serial_bridge(uint64_t now_us)
{
    static uint8_t frame_buf[LTV_TVB_MAX_COBS_FRAME];
    static size_t frame_pos = 0u;
    static bool discard = false;
    uint8_t byte = 0u;

    /* Bound serial work per tick, even with a continuously busy UART. */
    for (size_t budget = 0u; budget < 512u &&
         uart_read_bytes((uart_port_t)CONFIG_LTV_TVBOX_UART_PORT, &byte, 1u, 0) == 1;
         ++budget) {
        if (discard) {
            if (byte == 0u) discard = false;
            continue;
        }
        if (frame_pos >= sizeof(frame_buf)) {
            frame_pos = 0u;
            discard = byte != 0u;
            continue;
        }
        frame_buf[frame_pos++] = byte;
        if (byte == 0x00u) {
            uint8_t msg_type = 0u;
            uint8_t seq = 0u;
            uint8_t body[LTV_TVB_MAX_BODY_BYTES];
            size_t body_len = 0u;
            if (ltv_tvb_unpack_frame(frame_buf, frame_pos, &msg_type, &seq,
                                     body, sizeof(body), &body_len)) {
                if (msg_type == LTV_TVB_MSG_PING) {
                    uint8_t resp[32];
                    size_t rlen = ltv_tvb_pack_frame(LTV_TVB_MSG_PONG, seq, NULL, 0u, resp, sizeof(resp));
                    if (rlen > 0u) {
                        uart_write_bytes((uart_port_t)CONFIG_LTV_TVBOX_UART_PORT, (const char *)resp, rlen);
                    }
                    /* Heartbeat proves link liveness, never durable storage. */
                } else if (msg_type == LTV_TVB_MSG_DURABLE_RECEIPT) {
                    (void)ltv_tvb_persist_receipt(&g_persistence, &g_store, seq,
                                                  body, body_len, now_us);
                } else if (msg_type == LTV_TVB_MSG_CACHE_IMPORT) {
                    ltv_tvb_record_t rec;
                    if (ltv_tvb_decode_record(body, body_len, &rec)) {
                        ltv_data_burst_frame_t frame = {0};
                        frame.origin_id = rec.origin_id;
                        frame.bundle_seq = rec.bundle_seq;
                        frame.frag_idx = rec.frag_idx;
                        frame.frag_total = rec.frag_total;
                        frame.priority = rec.priority;
                        frame.payload_len = rec.payload_len;
                        memcpy(frame.payload, rec.payload, rec.payload_len);
                        uint8_t reply[LTV_TVB_RECORD_MAX_BYTES + 1u];
                        reply[0] = ltv_store_import_cached(&g_store, &frame, rec.created_at_s) ? 1u : 0u;
                        memcpy(reply + 1u, body, body_len);
                        uint8_t wire[LTV_TVB_MAX_COBS_FRAME];
                        size_t len = ltv_tvb_pack_frame(LTV_TVB_MSG_CACHE_ACK, seq,
                            reply, body_len + 1u, wire, sizeof(wire));
                        if (len) uart_write_bytes((uart_port_t)CONFIG_LTV_TVBOX_UART_PORT,
                                                  (const char *)wire, len);
                    }
                } else if (msg_type == LTV_TVB_MSG_PUSH_TX_ITEM && body_len >= 2u) {
                    /* body[0] = priority, body[1..] = compressed payload or message bytes */
                    /* This legacy request lacks immutable identity and a
                     * durable transaction contract. Reject it until the
                     * identity-preserving cache import protocol is defined.
                     * In particular, never report STORAGE_ACK for a RAM enqueue. */
                    ESP_LOGW(TAG, "Legacy PUSH_TX_ITEM rejected: durable bridge pending");
                }
            }
            frame_pos = 0u;
        }
    }
}

static void pump_tvbox_persistence(uint64_t now_us)
{
    uint8_t wire[LTV_TVB_MAX_COBS_FRAME];
    size_t n = ltv_tvb_persist_next(&g_persistence, &g_store, now_us,
                                    wire, sizeof(wire));
    if (n) {
        int written = uart_write_bytes((uart_port_t)CONFIG_LTV_TVBOX_UART_PORT,
                                       (const char *)wire, n);
        if (written != (int)n)
            ESP_LOGW(TAG, "Serial persistence write incomplete; retry by timeout");
    }
}

#endif /* normal serial persistence loop */

void app_main(void)
{
#if defined(CONFIG_LTV_BOARD_HELTEC_V4) && defined(CONFIG_LTV_V4_REV_UNCONFIRMED)
    ESP_LOGE(TAG, "V4 revision unconfirmed; select exact FEM profile before radio initialization");
    return;
#endif
#if defined(CONFIG_LTV_BOARD_CUSTOM_SX127X)
    ESP_LOGE(TAG, "Custom SX127x profile not implemented; refusing radio initialization");
    return;
#endif
#if defined(CONFIG_LTV_BOARD_CUSTOM_SX126X) && !defined(CONFIG_LTV_CUSTOM_SX126X_CONFIRMED)
    ESP_LOGE(TAG, "External SX126x hardware unconfirmed; refusing radio initialization");
    return;
#endif
    esp_err_t ret = nvs_flash_init();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed (%s); refusing automatic erase", esp_err_to_name(ret));
        return;
    }

    ltv_board_config_t board;
    ltv_lora_make_board_config(selected_preset_from_kconfig(), &board);
    board.pins.mosi_gpio = CONFIG_LTV_PIN_SPI_MOSI;
    board.pins.miso_gpio = CONFIG_LTV_PIN_SPI_MISO;
    board.pins.sck_gpio = CONFIG_LTV_PIN_SPI_SCK;
    board.pins.nss_gpio = CONFIG_LTV_PIN_SPI_NSS;
    board.pins.rst_gpio = CONFIG_LTV_PIN_RADIO_RST;
    board.pins.busy_gpio = CONFIG_LTV_PIN_RADIO_BUSY;
    board.pins.dio_irq_gpio = CONFIG_LTV_PIN_RADIO_DIO_IRQ;
    board.pins.vext_gpio = CONFIG_LTV_PIN_VEXT_CTRL;
    board.pins.fem_csd_gpio = CONFIG_LTV_PIN_FEM_CSD;
    board.pins.fem_cps_gpio = CONFIG_LTV_PIN_FEM_CPS;

#if defined(CONFIG_LTV_RF_BAND_433_ISM)
    board.band = LTV_BAND_433_ISM;
#else
    board.band = LTV_BAND_915_928;
#endif

#if defined(CONFIG_LTV_BOARD_CUSTOM_SX126X)
    board.spi_clock_hz = CONFIG_LTV_CUSTOM_SPI_HZ;
    board.has_tcxo_dio3 = CONFIG_LTV_CUSTOM_TCXO_MV != 0;
    board.tcxo_Mv = CONFIG_LTV_CUSTOM_TCXO_MV;
#if defined(CONFIG_LTV_CUSTOM_DIO2_RF_SWITCH)
    board.dio2_rf_switch = true;
#else
    board.dio2_rf_switch = false;
#endif
    /* External modules needing independent RXEN/TXEN or a different FEM
     * truth table require their own verified bus implementation. */
    if (board.pins.fem_csd_gpio >= 0 || board.pins.fem_cps_gpio >= 0 ||
        board.pins.vext_gpio >= 0 || board.pins.busy_gpio < 0 ||
        board.pins.dio_irq_gpio < 0 ||
        (board.chip == LTV_CHIP_SX1268 && board.band != LTV_BAND_433_ISM)) {
        ESP_LOGE(TAG, "Unsupported external SX126x wiring/band");
        return;
    }
#endif
#if defined(CONFIG_LTV_BENCH_USB_SESSION)
    /* Conservative SPI during physical bring-up; RF settings unchanged. */
    board.spi_clock_hz = 2000000u;
    ESP_LOGI(TAG, "BENCH_SPI_HZ=%lu", (unsigned long)board.spi_clock_hz);
#endif
    const int radio_pins[] = {board.pins.mosi_gpio, board.pins.miso_gpio,
        board.pins.sck_gpio, board.pins.nss_gpio, board.pins.rst_gpio,
        board.pins.busy_gpio, board.pins.dio_irq_gpio, board.pins.vext_gpio,
        board.pins.fem_csd_gpio, board.pins.fem_cps_gpio};
    for (size_t k = 0; k < sizeof(radio_pins)/sizeof(radio_pins[0]); ++k) {
        if (radio_pins[k] >= 0 && (radio_pins[k] == CONFIG_LTV_TVBOX_UART_TX_GPIO ||
                                  radio_pins[k] == CONFIG_LTV_TVBOX_UART_RX_GPIO)) {
            ESP_LOGE(TAG, "Radio and TV Box UART GPIO conflict");
            return;
        }
    }
    ltv_bus_port_t bus;
    if (ltv_esp_init_bus_port(&board, &bus) != LTV_RADIO_OK) {
        ESP_LOGE(TAG, "Failed to initialize SPI/GPIO bus for LoRa transceiver");
        return;
    }

    ltv_radio_status_t bind_status;
    if (board.chip == LTV_CHIP_SX1262 || board.chip == LTV_CHIP_SX1268) {
        bind_status = ltv_sx126x_bind(&g_radio, &g_sx126x, &board, &bus);
    } else {
        bind_status = ltv_sx127x_bind(&g_radio, &g_sx127x, &board, &bus);
    }
    if (bind_status != LTV_RADIO_OK) {
        ESP_LOGE(TAG, "Radio HAL bind failed (%d)", (int)bind_status);
        return;
    }
#if defined(CONFIG_LTV_BENCH_AUTH_V4)
    if (!ltv_auth_bench_install_gate(&g_radio)) return;
#elif defined(CONFIG_LTV_BENCH_USB_SESSION)
    if (!ltv_bench_install_tx_gate(&g_radio)) return;
#elif !defined(CONFIG_LTV_EXPERIMENTAL_RF_TX)
    /* Defense in depth: the FSM is not ticked and no caller can invoke TX
     * through this HAL in a receive-only bring-up image. */
    g_radio.transmit = rf_tx_locked;
    ESP_LOGI(TAG, "RF_TX_LOCKED");
#endif

    ltv_dtn_node_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.node_id = (uint16_t)CONFIG_LTV_NODE_ID;
#if defined(CONFIG_LTV_NODE_ROLE_GATEWAY)
    cfg.role = LTV_ROLE_GATEWAY_FIXED;
    cfg.beacon_interval_ms = 5000u;
#else
    cfg.role = LTV_ROLE_BOAT_MOBILE;
    cfg.beacon_interval_ms = 8000u;
#endif
    ltv_lora_make_band_plan(board.band, (CONFIG_LTV_BURST_BW_KHZ == 500), &cfg.band_plan);
    cfg.band_plan.ctrl_freq_hz = (uint32_t)CONFIG_LTV_CTRL_FREQ_HZ;
    cfg.band_plan.discovery_mod.freq_hz = cfg.band_plan.ctrl_freq_hz;
    cfg.band_plan.data_base_freq_hz = (uint32_t)CONFIG_LTV_DATA_BASE_FREQ_HZ;
    cfg.band_plan.data_channel_count = (uint8_t)CONFIG_LTV_DATA_CHANNEL_COUNT;
    cfg.band_plan.burst_fast_mod.bw_khz = (uint16_t)CONFIG_LTV_BURST_BW_KHZ;
    cfg.band_plan.burst_fast_mod.sf = (uint8_t)CONFIG_LTV_BURST_SF;
    cfg.band_plan.burst_fast_mod.cr_denom = (uint8_t)CONFIG_LTV_BURST_CR_DENOM;
    cfg.band_plan.burst_fast_mod.tx_power_dbm = (int8_t)CONFIG_LTV_TX_POWER_DBM;
    cfg.max_burst_packets = (uint8_t)CONFIG_LTV_MAX_BURST_PACKETS;
#if defined(CONFIG_LTV_BENCH_USB_SESSION)
    if (cfg.node_id != 1u && cfg.node_id != 2u) {
        ESP_LOGE(TAG, "Bench requires NODE 1 or 2");
        return;
    }
    cfg.manual_beacons_only = true;
    cfg.expected_peer_id = (uint16_t)(3u - cfg.node_id);
    cfg.max_burst_packets = 2u;
    cfg.band_plan.discovery_mod.tx_power_dbm = 2;
    cfg.band_plan.burst_fast_mod.tx_power_dbm = 2;
    cfg.band_plan.burst_medium_mod.tx_power_dbm = 2;
    cfg.band_plan.burst_robust_mod.tx_power_dbm = 2;
    cfg.band_plan.data_channel_count = 1u;
#endif
#if defined(CONFIG_LTV_ADR_ENABLE) && !defined(CONFIG_LTV_BENCH_USB_SESSION)
    cfg.adr_enabled = true;
#endif
#if defined(CONFIG_LTV_BENCH_AUTH_V4)
    ltv_store_init(&g_store,cfg.node_id);
    ltv_auth_bench_run(&g_radio,&g_store,cfg.node_id,&cfg.band_plan.discovery_mod);
    return;
#else
    /* Provisioned prototype group key (override via NVS in field deployment) */
    memcpy(cfg.network_psk, "LORA-DTN-UEA-V2!", 16u);

    ltv_store_init(&g_store, cfg.node_id);
    ltv_tvb_persist_init(&g_persistence);
    ret = init_tvbox_uart();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "TV Box UART init failed (%s)", esp_err_to_name(ret));
        return;
    }

    if (!ltv_dtn_node_init(&g_dtn_node, &cfg, &g_radio, &g_store)) {
        ESP_LOGE(TAG, "Radio initialization failed (preset=%d, freq=%lu Hz)",
                 (int)board.preset, (unsigned long)cfg.band_plan.ctrl_freq_hz);
        return;
    }

    ESP_LOGI(TAG, "LoRa-TvBox DTN v2 started: node=%u role=%u band=%s burst=%ukHz/SF%u",
             cfg.node_id, (unsigned)cfg.role,
             (board.band == LTV_BAND_915_928) ? "915-928MHz" : "433MHz",
             (unsigned)cfg.band_plan.burst_fast_mod.bw_khz,
             (unsigned)cfg.band_plan.burst_fast_mod.sf);

    ESP_LOGI(TAG, "BRINGUP_READY UART%d TX=%d RX=%d baud=%d FEM_CSD=%d FEM_MODE=%d",
             CONFIG_LTV_TVBOX_UART_PORT, CONFIG_LTV_TVBOX_UART_TX_GPIO,
             CONFIG_LTV_TVBOX_UART_RX_GPIO, CONFIG_LTV_TVBOX_UART_BAUD,
             board.pins.fem_csd_gpio, board.pins.fem_cps_gpio);
#if defined(CONFIG_LTV_BENCH_USB_SESSION)
    /* Isolated synthetic RAM records: never bridge them into SQLite. */
    ltv_bench_run(&g_dtn_node, &g_store);
#else
    for (;;) {
        uint64_t now_us = (uint64_t)esp_timer_get_time();
        poll_tvbox_serial_bridge(now_us);
#if defined(CONFIG_LTV_EXPERIMENTAL_RF_TX)
        ltv_dtn_node_tick(&g_dtn_node, now_us);
#endif
        pump_tvbox_persistence((uint64_t)esp_timer_get_time());
        vTaskDelay(pdMS_TO_TICKS(5));
    }
#endif
#endif /* !AUTH bench */
}
#endif
