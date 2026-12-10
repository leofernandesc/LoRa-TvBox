#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define assert(cond)                                                                     \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
            fflush(stderr);                                                              \
            exit(1);                                                                     \
        }                                                                                \
    } while (0)

#include "dtn_auth.h"
#include "dtn_bundle_store.h"
#include "dtn_session_fsm.h"
#include "dtn_wire.h"
#include "lora_hal.h"
#include "mock_air.h"
#include "telemetry_codec.h"
#include "tvbox_bridge.h"
#include "tvbox_persistence.h"

/* ---- Mock SPI Bus Inspector for Hardware Driver Tests (SX1262 & SX1278) ---- */
typedef struct {
    bool is_sx126x;
    uint8_t regs_127x[128];
    uint8_t regs_126x_tx_mod;
    uint8_t regs_126x_rx_gain;
    bool fem_rx_en;
    bool fem_tx_hp;
    bool fail_set_tx;
    bool in_rx_126x;
    bool require_standby_for_cad;
    bool cad_never_done;
    bool cad_started;
    bool cad_busy;
    unsigned cad_from_rx_rejected;
    bool rx_override;
    bool fail_packet_status;
    uint16_t rx_irq;
    uint8_t rx_len, rx_start, rx_rssi, rx_snr;
    uint8_t rx_bytes[255];
    uint32_t spi_calls;
    unsigned tcxo_commands;
    uint8_t tcxo_code;
} fake_spi_chip_t;

static int fake_spi_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    fake_spi_chip_t *c = (fake_spi_chip_t *)ctx;
    c->spi_calls++;
    if (rx) {
        memset(rx, 0, len);
    }
    if (!c->is_sx126x && len >= 2u && tx) {
        uint8_t addr = (uint8_t)(tx[0] & 0x7Fu);
        if ((tx[0] & 0x80u) != 0u) {
            if (addr == 0x12u) {
                /* SX127x RegIrqFlags is write-1-to-clear on hardware! */
                c->regs_127x[0x12u] &= (uint8_t)~tx[1];
            } else {
                c->regs_127x[addr] = tx[1];
            }
            if (addr == 0x01u && (tx[1] & 0x07u) == 0x03u) {
                /* Simulate immediate TxDone IRQ when entering TX mode */
                c->regs_127x[0x12u] |= 0x08u;
            }
            if (addr == 0x01u && (tx[1] & 0x07u) == 0x07u) {
                /* Simulate CadDone (channel clear) */
                c->regs_127x[0x12u] |= 0x04u;
            }
        } else if (rx) {
            rx[1] = c->regs_127x[addr];
        }
    } else if (c->is_sx126x && len >= 1u && tx) {
        if (tx[0] == 0x83u && c->fail_set_tx) return -1;
        if (tx[0] == 0x80u) { c->in_rx_126x = false; c->cad_started = false; }
        if (tx[0] == 0x82u) { c->in_rx_126x = true; c->cad_started = false; }
        if (tx[0] == 0xC5u) {
            if (c->require_standby_for_cad && c->in_rx_126x) {
                c->cad_from_rx_rejected++;
                return -1;
            }
            c->cad_started = true;
        }
        if (tx[0] == 0x97u && len == 5u) {
            c->tcxo_commands++;
            c->tcxo_code = tx[1];
        } else if (tx[0] == 0x0Du && len >= 4u) {
            uint16_t addr = (uint16_t)(((uint16_t)tx[1] << 8) | tx[2]);
            if (addr == 0x0889u) c->regs_126x_tx_mod = tx[3];
            if (addr == 0x08ACu) c->regs_126x_rx_gain = tx[3];
        } else if (tx[0] == 0x1Du && len >= 5u && rx) {
            uint16_t addr = (uint16_t)(((uint16_t)tx[1] << 8) | tx[2]);
            if (addr == 0x0889u) rx[4] = c->regs_126x_tx_mod;
            if (addr == 0x08ACu) rx[4] = c->regs_126x_rx_gain;
        } else if (c->rx_override && tx[0] == 0x02u && len == 3u) {
            c->rx_irq &= (uint16_t)~(((uint16_t)tx[1] << 8) | tx[2]);
        } else if (c->rx_override && tx[0] == 0x12u && len == 4u && rx) {
            rx[2] = (uint8_t)(c->rx_irq >> 8);
            rx[3] = (uint8_t)c->rx_irq;
        } else if (c->rx_override && tx[0] == 0x13u && len == 4u && rx) {
            rx[1] = 0x54u; rx[2] = c->rx_len; rx[3] = c->rx_start;
        } else if (c->rx_override && tx[0] == 0x1Eu && rx) {
            if (tx[1] != c->rx_start || tx[2] != 0u ||
                len != 3u + c->rx_len) return -1;
            memcpy(rx + 3u, c->rx_bytes, c->rx_len);
        } else if (c->rx_override && tx[0] == 0x14u && len == 5u && rx) {
            if (c->fail_packet_status) return -1;
            rx[1] = 0x54u; rx[2] = c->rx_rssi; rx[3] = c->rx_snr; rx[4] = 100u;
        } else if (tx[0] == 0x12u && len >= 4u && rx) {
            /* Return TxDone (bit 0) + CadDone (bit 7) */
            rx[2] = (c->cad_started && c->cad_busy) ? 0x01u : 0u;
            rx[3] = (c->cad_started && c->cad_never_done) ? 0x01u : 0x81u;
        }
    }
    return 0;
}

static void fake_gpio_noop(void *ctx, int level) { (void)ctx; (void)level; }
static int fake_busy_low(void *ctx) { (void)ctx; return 0; }
static void fake_delay_noop(void *ctx, uint32_t us) { (void)ctx; (void)us; }
static void fake_fem_cb(void *ctx, bool rx_en, bool tx_hp)
{
    fake_spi_chip_t *c = (fake_spi_chip_t *)ctx;
    c->fem_rx_en = rx_en;
    c->fem_tx_hp = tx_hp;
}

static void test_board_presets_and_toa(void)
{
    ltv_board_config_t v4, v3, v2, ra02;
    ltv_lora_make_board_config(LTV_BOARD_PRESET_HELTEC_V4, &v4);
    ltv_lora_make_board_config(LTV_BOARD_PRESET_HELTEC_V3, &v3);
    ltv_lora_make_board_config(LTV_BOARD_PRESET_HELTEC_V2, &v2);
    ltv_lora_make_board_config(LTV_BOARD_PRESET_ESP32_RA02_433, &ra02);

    assert(v4.chip == LTV_CHIP_SX1262 && v4.band == LTV_BAND_915_928 && v4.pins.fem_cps_gpio >= 0);
    assert(v3.chip == LTV_CHIP_SX1262 && v3.band == LTV_BAND_915_928 && v3.pins.fem_cps_gpio == -1);
    assert(v2.chip == LTV_CHIP_SX1276 && v2.band == LTV_BAND_915_928);
    assert(ra02.chip == LTV_CHIP_SX1278 && ra02.band == LTV_BAND_433_ISM);

    ltv_band_plan_t plan915;
    ltv_lora_make_band_plan(LTV_BAND_915_928, true, &plan915);
    assert(plan915.burst_fast_mod.bw_khz == 500u);
    assert(plan915.burst_fast_mod.sf == 7u);
    assert(plan915.burst_fast_mod.cr_denom == 5u);
    assert(plan915.burst_fast_mod.explicit_header && plan915.burst_fast_mod.crc_enabled);

    /* Semtech exact formula: 255 bytes @ SF7, BW500, CR4/5, Preamble=8, Explicit, CRC=1 => 99,904 us */
    uint32_t toa_255 = ltv_lora_time_on_air_us(&plan915.burst_fast_mod, 255u);
    assert(toa_255 == 99904u);

    printf("[PASS] Board presets (Heltec V4/V3/V2 & 433 RA-02) + exact 255B ToA (%lu us)\n",
           (unsigned long)toa_255);
}

static void test_sx1262_and_sx1278_drivers(void)
{
    /* 1. Heltec V4 SX1262 @ 916.7 MHz BW500 SF7 */
    fake_spi_chip_t chip1262 = { .is_sx126x = true, .regs_126x_tx_mod = 0x04u };
    ltv_bus_port_t bus1262 = {
        .ctx = &chip1262,
        .spi_transfer = fake_spi_xfer,
        .set_nss = fake_gpio_noop,
        .set_rst = fake_gpio_noop,
        .get_busy = fake_busy_low,
        .set_fem_mode = fake_fem_cb,
        .delay_us = fake_delay_noop
    };
    ltv_board_config_t v4;
    ltv_band_plan_t plan915;
    ltv_lora_make_board_config(LTV_BOARD_PRESET_HELTEC_V4, &v4);
    ltv_lora_make_band_plan(LTV_BAND_915_928, true, &plan915);

    ltv_radio_hal_t hal1262;
    ltv_sx126x_ctx_t ctx1262;
    assert(ltv_sx126x_bind(&hal1262, &ctx1262, &v4, &bus1262) == LTV_RADIO_OK);
    assert(hal1262.init(&hal1262) == LTV_RADIO_OK);
    assert(chip1262.regs_126x_rx_gain == 0x96u); /* Boosted RX gain enabled */
    assert(hal1262.configure(&hal1262, &plan915.burst_fast_mod) == LTV_RADIO_OK);
    /* Datasheet 15.1: bit 2 of 0x0889 cleared for BW 500 kHz! */
    assert((chip1262.regs_126x_tx_mod & 0x04u) == 0u);

    uint8_t dummy255[255];
    memset(dummy255, 0xAB, sizeof(dummy255));
    bool busy = true;
    assert(hal1262.cad_check(&hal1262, &busy) == LTV_RADIO_OK && !busy);
    assert(hal1262.transmit(&hal1262, dummy255, 255u, 500u) == LTV_RADIO_OK);
    chip1262.fail_set_tx = true;
    assert(hal1262.transmit(&hal1262, dummy255, 255u, 500u) == LTV_RADIO_ERR_BUS);
    assert(!chip1262.fem_tx_hp && !chip1262.fem_rx_en);
    chip1262.fail_set_tx = false;

    /* Reproduce the hardware-only difference: CAD immediately after RX.
     * This mock refuses SetCad if RX was not explicitly stopped. */
    chip1262.require_standby_for_cad = true;
    assert(hal1262.start_rx_continuous(&hal1262) == LTV_RADIO_OK);
    assert(hal1262.cad_check(&hal1262, &busy) == LTV_RADIO_OK && !busy);
    assert(chip1262.cad_from_rx_rejected == 0u && chip1262.in_rx_126x && ctx1262.in_rx);
    chip1262.cad_busy = true;
    assert(hal1262.cad_check(&hal1262, &busy) == LTV_RADIO_OK && busy);
    assert(chip1262.in_rx_126x && ctx1262.in_rx);
    chip1262.cad_busy = false; chip1262.cad_never_done = true;
    assert(hal1262.cad_check(&hal1262, &busy) == LTV_RADIO_ERR_TIMEOUT);
    assert(!ctx1262.in_rx && !chip1262.in_rx_126x && !chip1262.fem_tx_hp && !chip1262.fem_rx_en);
    chip1262.cad_never_done = false;
    assert(hal1262.start_rx_continuous(&hal1262) == LTV_RADIO_OK);
    assert(hal1262.cad_check(&hal1262, &busy) == LTV_RADIO_OK && !busy);

    /* Actual driver receive path: nonzero FIFO pointer, 17-byte beacon,
     * full-length 255-byte DATA buffer, signed SNR and explicit SPI failure. */
    chip1262.rx_override = true;
    chip1262.rx_start = 73u;
    chip1262.rx_rssi = 126u; chip1262.rx_snr = 0xECu; /* -63 dBm, -5 dB */
    ltv_beacon_frame_t beacon = {0}, decoded;
    beacon.src_id = 2u; beacon.total_bundles = 3u; beacon.inventory_digest = 0xCBB937ABu;
    chip1262.rx_len = (uint8_t)ltv_encode_beacon(&beacon, chip1262.rx_bytes, sizeof(chip1262.rx_bytes));
    assert(chip1262.rx_len == 17u);
    chip1262.rx_irq = 0x0002u;
    uint8_t received[255];
    ltv_rx_result_t result;
    assert(hal1262.poll_rx(&hal1262, received, sizeof(received), &result) == LTV_RADIO_OK);
    assert(result.packet_received && result.length == 17u && result.rssi_dbm == -63 && result.snr_db == -5);
    assert(memcmp(received, chip1262.rx_bytes, 17u) == 0);
    assert(ltv_decode_beacon(received, result.length, &decoded) && decoded.src_id == 2u);
    assert(chip1262.rx_irq == 0u);
    assert(hal1262.poll_rx(&hal1262, received, sizeof(received), &result) == LTV_RADIO_OK && !result.packet_received);
    chip1262.rx_len = 255u; chip1262.rx_start = 1u; chip1262.rx_irq = 0x0002u;
    for (size_t k = 0; k < sizeof(chip1262.rx_bytes); ++k) chip1262.rx_bytes[k] = (uint8_t)(k ^ 0xA5u);
    assert(hal1262.poll_rx(&hal1262, received, sizeof(received), &result) == LTV_RADIO_OK);
    assert(result.packet_received && result.length == 255u && memcmp(received, chip1262.rx_bytes, 255u) == 0);
    chip1262.rx_irq = 0x0042u;
    assert(hal1262.poll_rx(&hal1262, received, sizeof(received), &result) == LTV_RADIO_ERR_CRC);
    assert(!result.packet_received && result.crc_error);
    chip1262.rx_irq = 0x0002u;
    assert(hal1262.poll_rx(&hal1262, received, 16u, &result) == LTV_RADIO_ERR_INVALID_ARG && !result.packet_received);
    chip1262.rx_irq = 0x0002u; chip1262.fail_packet_status = true;
    assert(hal1262.poll_rx(&hal1262, received, sizeof(received), &result) == LTV_RADIO_ERR_BUS && !result.packet_received);
    chip1262.fail_packet_status = false; chip1262.rx_override = false;
    printf("[PASS] SX1262 FIFO RX lengths/offset, beacon decode, RSSI/SNR, CRC and SPI failure\n");

    /* External SX1262: no implied Heltec TCXO/FEM/pins. */
    ltv_board_config_t ext;
    ltv_lora_make_board_config(LTV_BOARD_PRESET_CUSTOM_SX1262, &ext);
    assert(ext.chip == LTV_CHIP_SX1262 && ext.pins.nss_gpio < 0 &&
           !ext.has_tcxo_dio3 && !ext.dio2_rf_switch && ext.pins.fem_csd_gpio < 0);
    chip1262.tcxo_commands = 0u;
    assert(ltv_sx126x_bind(&hal1262, &ctx1262, &ext, &bus1262) == LTV_RADIO_OK);
    assert(hal1262.init(&hal1262) == LTV_RADIO_OK && chip1262.tcxo_commands == 0u);
    const uint16_t voltages[] = {1600,1700,1800,2200,2400,2700,3000,3300};
    ext.has_tcxo_dio3 = true;
    for (uint8_t k = 0; k < 8u; ++k) {
        ext.tcxo_Mv = voltages[k];
        assert(ltv_sx126x_bind(&hal1262, &ctx1262, &ext, &bus1262) == LTV_RADIO_OK);
        assert(hal1262.init(&hal1262) == LTV_RADIO_OK && chip1262.tcxo_code == k);
    }
    ext.tcxo_Mv = 2000u;
    assert(ltv_sx126x_bind(&hal1262, &ctx1262, &ext, &bus1262) == LTV_RADIO_OK);
    assert(hal1262.init(&hal1262) == LTV_RADIO_ERR_INVALID_ARG);

    /* 2. Bench 433 MHz RA-02 SX1278 @ 433.92 MHz BW500 SF7 */
    fake_spi_chip_t chip1278 = { .is_sx126x = false };
    chip1278.regs_127x[0x42u] = 0x12u; /* RegVersion */
    ltv_bus_port_t bus1278 = bus1262;
    bus1278.ctx = &chip1278;

    ltv_board_config_t ra02;
    ltv_band_plan_t plan433;
    ltv_lora_make_board_config(LTV_BOARD_PRESET_ESP32_RA02_433, &ra02);
    ltv_lora_make_band_plan(LTV_BAND_433_ISM, true, &plan433);

    ltv_radio_hal_t hal1278;
    ltv_sx127x_ctx_t ctx1278;
    assert(ltv_sx127x_bind(&hal1278, &ctx1278, &ra02, &bus1278) == LTV_RADIO_OK);
    assert(hal1278.init(&hal1278) == LTV_RADIO_OK);
    assert(hal1278.configure(&hal1278, &plan433.burst_fast_mod) == LTV_RADIO_OK);
    /* Semtech SX127x Errata 2.1 for 433 MHz @ BW500: 0x36=0x02, 0x3A=0x7F */
    assert(chip1278.regs_127x[0x36u] == 0x02u);
    assert(chip1278.regs_127x[0x3Au] == 0x7Fu);
    assert(hal1278.cad_check(&hal1278, &busy) == LTV_RADIO_OK && !busy);
    assert(hal1278.transmit(&hal1278, dummy255, 255u, 500u) == LTV_RADIO_OK);

    printf("[PASS] Hardware register drivers SX1262 (Heltec V4) & SX1278 (433 MHz RA-02) verified\n");
}

static void test_telemetry_truncation_and_delta_chunk(void)
{
    ltv_sensor_sample_t series[32];
    for (size_t i = 0; i < 32; ++i) {
        series[i] = (ltv_sensor_sample_t){
            .origin_id = 2u,
            .sequence = 1000u + (uint32_t)i,
            .timestamp_utc = LTV_TELEMETRY_EPOCH_2026_UTC + 3600u + (uint32_t)i * 30u,
            .latitude_deg = -3.119027 + (double)i * 0.00045,  /* Manaus Rio Negro */
            .longitude_deg = -60.021731 + (double)i * 0.00050,
            .speed_kmh = 28.0f,
            .temperature_c = 30.5f + (float)(i % 3) * 0.25f,
            .humidity_pct = 78.0f + (float)(i % 4),
            .co_ppm = 14.0f + (float)(i * 2),
            .co2_ppm = 420.0f + (float)(i * 4),
            .gps_fix_valid = true,
            .sensor_flags = LTV_SENSOR_FLAG_GAS_ALERT
        };
    }

    uint8_t single[LTV_TELEMETRY_SINGLE_BYTES];
    ltv_sensor_sample_t dec0;
    assert(ltv_telemetry_encode_sample(&series[0], single));
    assert(ltv_telemetry_decode_sample(single, &dec0));
    assert(dec0.origin_id == 2u && dec0.sequence == 1000u);
    assert(fabs(dec0.latitude_deg - series[0].latitude_deg) < 0.00002); /* < 2m GPS precision! */
    assert(fabs(dec0.longitude_deg - series[0].longitude_deg) < 0.00002);
    assert(fabsf(dec0.temperature_c - series[0].temperature_c) < 0.01f);
    assert(fabsf(dec0.humidity_pct - series[0].humidity_pct) < 0.01f);
    assert(fabsf(dec0.co_ppm - series[0].co_ppm) < 0.01f);
    assert(fabsf(dec0.co2_ppm - series[0].co2_ppm) < 0.01f);

    /* Pack into <= 240 bytes (1 burst packet payload!) */
    uint8_t chunk[LTV_DTN_MAX_DATA_PAYLOAD];
    size_t written = 0u, encoded = 0u;
    assert(ltv_telemetry_chunk_encode(series, 32u, chunk, sizeof(chunk), &written, &encoded));
    assert(encoded == 32u && written == 237u); /* 2 + 18 + 31*7 = 237 bytes <= 240 bytes! */

    ltv_sensor_sample_t decoded[32];
    size_t dec_cnt = 0u;
    assert(ltv_telemetry_chunk_decode(chunk, written, decoded, 32u, &dec_cnt));
    assert(dec_cnt == 32u);
    for (size_t i = 0; i < 32u; ++i) {
        assert(decoded[i].sequence == series[i].sequence);
        assert(decoded[i].timestamp_utc == series[i].timestamp_utc);
        assert(fabs(decoded[i].latitude_deg - series[i].latitude_deg) < 0.00003);
        assert(fabsf(decoded[i].temperature_c - series[i].temperature_c) <= 0.25f);
    }
    printf("[PASS] Sensor/GPS binary truncation: 32 full samples packed in %zu bytes (~7.4 B/sample)\n", written);
}

static void run_end_to_end_dtn_network_test(ltv_board_preset_t preset, const char *label)
{
    ltv_mock_air_medium_t air;
    ltv_mock_air_init(&air, 20261205u);

    ltv_board_config_t board;
    ltv_lora_make_board_config(preset, &board);

    ltv_radio_hal_t r_boat1, r_boat2, r_gw;
    ltv_mock_radio_node_t m_boat1, m_boat2, m_gw;
    assert(ltv_mock_radio_bind(&r_boat1, &m_boat1, &air, &board) == LTV_RADIO_OK);
    assert(ltv_mock_radio_bind(&r_boat2, &m_boat2, &air, &board) == LTV_RADIO_OK);
    assert(ltv_mock_radio_bind(&r_gw, &m_gw, &air, &board) == LTV_RADIO_OK);

    ltv_bundle_store_t s_boat1, s_boat2, s_gw;
    ltv_store_init(&s_boat1, 10u);
    ltv_store_init(&s_boat2, 20u);
    ltv_store_init(&s_gw, 99u);

    ltv_dtn_node_cfg_t cfg = {0};
    ltv_lora_make_band_plan(board.band, true, &cfg.band_plan);
    cfg.max_burst_packets = 32u;
    cfg.adr_enabled = true;
    cfg.tvbox_durable_ready = true;
    cfg.beacon_interval_ms = 5000u;
    memcpy(cfg.network_psk, "TEST-PSK-16BYTES", 16u);

    ltv_dtn_node_t n_boat1, n_boat2, n_gw;
    cfg.node_id = 10u; cfg.role = LTV_ROLE_BOAT_MOBILE;
    assert(ltv_dtn_node_init(&n_boat1, &cfg, &r_boat1, &s_boat1));

    cfg.node_id = 20u; cfg.role = LTV_ROLE_BOAT_MOBILE;
    assert(ltv_dtn_node_init(&n_boat2, &cfg, &r_boat2, &s_boat2));

    cfg.node_id = 99u; cfg.role = LTV_ROLE_GATEWAY_FIXED;
    assert(ltv_dtn_node_init(&n_gw, &cfg, &r_gw, &s_gw));

    /* Initially Gateway is out of range (-140 dBm) while Boat 1 & Boat 2 meet on the river! */
    ltv_mock_air_set_link(&air, 0u, 2u, -140, -25, 1000u);
    ltv_mock_air_set_link(&air, 2u, 0u, -140, -25, 1000u);
    ltv_mock_air_set_link(&air, 1u, 2u, -140, -25, 1000u);
    ltv_mock_air_set_link(&air, 2u, 1u, -140, -25, 1000u);
    /* Inject 10% random packet loss on Boat1 <-> Boat2 to verify Selective ACK retransmission! */
    ltv_mock_air_set_link(&air, 0u, 1u, -85, 8, 100u);
    ltv_mock_air_set_link(&air, 1u, 0u, -85, 8, 0u);

    /* Boat 1 has:
     * - 10 telemetry chunks (seq 1..10), where seq 1..3 are ALREADY on Boat 2 (test Bloom/Watermark skip!)
     * - 1 urgent alert (P0)
     * - 1 large 900-byte report requiring 4 fragments! */
    uint8_t sample_payload[64];
    for (uint32_t i = 0; i < 10u; ++i) {
        memset(sample_payload, (int)(0x20u + i), sizeof(sample_payload));
        uint32_t seq = 0u;
        assert(ltv_store_enqueue_bundle(&s_boat1, LTV_PRIO_TELEMETRY_RECENT, 1000u + i,
                                        sample_payload, sizeof(sample_payload), &seq));
        if (seq <= 3u) {
            ltv_data_burst_frame_t pre = {
                .origin_id = 10u, .bundle_seq = seq, .frag_idx = 0u, .frag_total = 1u,
                .priority = LTV_PRIO_TELEMETRY_RECENT, .payload_len = sizeof(sample_payload)
            };
            memcpy(pre.payload, sample_payload, sizeof(sample_payload));
            assert(ltv_store_ingest_burst_frame(&s_boat2, &pre, 1000u, NULL, NULL));
        }
    }

    const char *sos_msg = "URGENT: MOTOR FAILURE NEAR IGARAPE";
    assert(ltv_store_enqueue_bundle(&s_boat1, LTV_PRIO_URGENT, 2000u,
                                    (const uint8_t *)sos_msg, strlen(sos_msg), NULL));

    uint8_t big_report[900];
    for (size_t i = 0; i < sizeof(big_report); ++i) {
        big_report[i] = (uint8_t)(i & 0xFFu);
    }
    uint32_t big_seq = 0u;
    assert(ltv_store_enqueue_bundle(&s_boat1, LTV_PRIO_LARGE_FRAGMENT, 1500u,
                                    big_report, sizeof(big_report), &big_seq));

    /* Boat 2 also has 2 own records to exchange back to Boat 1 on turn handoff! */
    assert(ltv_store_enqueue_bundle(&s_boat2, LTV_PRIO_TELEMETRY_RECENT, 1800u,
                                    (const uint8_t *)"BOAT2_CHUNK_A", 13u, NULL));
    assert(ltv_store_enqueue_bundle(&s_boat2, LTV_PRIO_TELEMETRY_RECENT, 1801u,
                                    (const uint8_t *)"BOAT2_CHUNK_B", 13u, NULL));

    /* Encounter 1: Boat 2 beacons -> Boat 1 & Boat 2 run Handshake + Bursts + SACK + Retries */
    (void)ltv_dtn_node_send_beacon(&n_boat2, air.clock_us);
    for (int step = 0; step < 80; ++step) {
        ltv_dtn_node_tick(&n_boat1, air.clock_us);
        ltv_dtn_node_tick(&n_boat2, air.clock_us);
        ltv_mock_air_advance_us(&air, 50000u);
    }
    /* Trigger second beacon if 10% packet loss left any slot un-ACKed in round 1 */
    (void)ltv_dtn_node_send_beacon(&n_boat2, air.clock_us);
    for (int step = 0; step < 80; ++step) {
        ltv_dtn_node_tick(&n_boat1, air.clock_us);
        ltv_dtn_node_tick(&n_boat2, air.clock_us);
        ltv_mock_air_advance_us(&air, 50000u);
    }

    /* Verify:
     * 1) Pre-existing seq 1..3 were NOT duplicated thanks to Handshake Watermarks/Bloom!
     * 2) Large 900-byte bundle was fragmented & reassembled byte-for-byte on Boat 2!
     * 3) Boat 1 received Boat 2's records (bidirectional exchange) AND kept all its own records! */
    assert(n_boat1.retransmissions_saved_by_bloom >= 3u);
    const ltv_reasm_entry_t *reasm_on_b2 = ltv_store_find_reassembled(&s_boat2, 10u, big_seq);
    assert(reasm_on_b2 != NULL && reasm_on_b2->total_len == sizeof(big_report));
    assert(memcmp(reasm_on_b2->data, big_report, sizeof(big_report)) == 0);
    assert(ltv_store_count_active(&s_boat1, NULL) == 17u); /* 15 own + 2 from Boat 2 (kept!) */
    assert(ltv_store_count_active(&s_boat2, NULL) == 17u);

    /* Encounter 2 (Store-Carry-Forward): Boat 1 moves away, Boat 2 arrives at Terrestrial Gateway! */
    ltv_mock_air_set_link(&air, 0u, 1u, -140, -25, 1000u);
    ltv_mock_air_set_link(&air, 1u, 0u, -140, -25, 1000u);
    ltv_mock_air_set_link(&air, 1u, 2u, -78, 11, 0u);
    ltv_mock_air_set_link(&air, 2u, 1u, -78, 11, 0u);

    (void)ltv_dtn_node_send_beacon(&n_gw, air.clock_us);
    for (int step = 0; step < 80; ++step) {
        ltv_dtn_node_tick(&n_boat2, air.clock_us);
        ltv_dtn_node_tick(&n_gw, air.clock_us);
        ltv_mock_air_advance_us(&air, 50000u);
    }

    /* Even a mock gateway claiming readiness only has RAM here.
     * Transfer is useful, but the sender must retain every item. */
    assert(ltv_store_count_active(&s_gw, NULL) == 17u);
    assert(ltv_store_count_active(&s_boat2, NULL) == 17u);
    assert(s_boat2.stats_gateway_purged == 0u);

    printf("[PASS] DTN Multi-Hop (%s): Bloom saved=%lu, Reassembled=900B, GW Purged=0 (volatile only)\n",
           label, (unsigned long)n_boat1.retransmissions_saved_by_bloom);
}

static void test_tvbox_cobs_bridge(void)
{
    uint8_t body[64];
    for (size_t i = 0; i < sizeof(body); ++i) {
        body[i] = (uint8_t)((i % 7u == 0u) ? 0x00u : (i * 3u)); /* Embed 0x00 bytes to test COBS! */
    }
    uint8_t wire[LTV_TVB_MAX_COBS_FRAME];
    size_t wlen = ltv_tvb_pack_frame(LTV_TVB_MSG_RX_INGEST_ITEM, 42u, body, sizeof(body), wire, sizeof(wire));
    assert(wlen > sizeof(body) && wire[wlen - 1u] == 0x00u);
    for (size_t i = 0; i < wlen - 1u; ++i) {
        assert(wire[i] != 0x00u); /* Zero-free interior guaranteed by COBS */
    }

    uint8_t out_type = 0u, out_seq = 0u, out_body[64];
    size_t out_len = 0u;
    assert(ltv_tvb_unpack_frame(wire, wlen, &out_type, &out_seq, out_body, sizeof(out_body), &out_len));
    assert(out_type == LTV_TVB_MSG_RX_INGEST_ITEM && out_seq == 42u && out_len == sizeof(body));
    assert(memcmp(out_body, body, sizeof(body)) == 0);

    /* Corrupt 1 bit -> CRC16 must reject */
    wire[5] ^= 0x04u;
    assert(!ltv_tvb_unpack_frame(wire, wlen, &out_type, &out_seq, out_body, sizeof(out_body), &out_len));
    printf("[PASS] TV Box high-speed COBS + CRC16-CCITT binary framing verified\n");
}

static void test_store_fail_closed(void)
{
    static ltv_bundle_store_t store;
    ltv_store_init(&store, 1u);
    uint8_t payload = 0x42u;
    for (size_t i = 0; i < LTV_STORE_MAX_ITEMS; ++i) {
        assert(ltv_store_enqueue_bundle(&store, LTV_PRIO_TELEMETRY_BULK,
                                        (uint32_t)i, &payload, 1u, NULL));
    }
    uint32_t before = store.next_local_seq;
    assert(!ltv_store_enqueue_bundle(&store, LTV_PRIO_URGENT, 1000u,
                                     &payload, 1u, NULL));
    assert(ltv_store_count_active(&store, NULL) == LTV_STORE_MAX_ITEMS);
    assert(store.next_local_seq == before);
    assert(store.items[0].valid && store.items[0].bundle_seq == 1u);

    ltv_store_init(&store, 1u);
    ltv_data_burst_frame_t frame = {0};
    frame.origin_id = 2u;
    frame.bundle_seq = 7u;
    frame.frag_total = 1u;
    frame.priority = LTV_PRIO_TELEMETRY_RECENT;
    frame.payload_len = 1u;
    frame.payload[0] = payload;
    bool duplicate = false;
    assert(ltv_store_ingest_burst_frame(&store, &frame, 1u, &duplicate, NULL));
    assert(!duplicate);
    assert(ltv_store_ingest_burst_frame(&store, &frame, 2u, &duplicate, NULL));
    assert(duplicate);
    frame.payload[0] ^= 1u;
    assert(!ltv_store_ingest_burst_frame(&store, &frame, 3u, &duplicate, NULL));
    assert(!duplicate);
    assert(store.items[0].payload[0] == payload);
    assert(ltv_store_count_active(&store, NULL) == 1u);
    printf("[PASS] Full queue backpressure and conflicting duplicate rejection\n");
}

static void test_identity_cache_import(void)
{
    static ltv_bundle_store_t store;
    ltv_store_init(&store, 1u);
    ltv_tvb_record_t rec = {0}, decoded;
    rec.origin_id = 77u; rec.bundle_seq = 900u; rec.frag_total = 1u;
    rec.priority = 2u; rec.created_at_s = 0x01020304u;
    rec.payload_len = 3u; rec.payload[0] = 0xAAu; rec.payload[2] = 0xBBu;
    uint8_t body[LTV_TVB_RECORD_MAX_BYTES];
    size_t n = ltv_tvb_encode_record(&rec, body, sizeof(body));
    const uint8_t expected[] = {0x00,0x4D,0x00,0x00,0x03,0x84,0x00,0x01,0x02,
                               0x01,0x02,0x03,0x04,0xAA,0x00,0xBB};
    assert(n == sizeof(expected) && memcmp(body, expected, n) == 0);
    assert(ltv_tvb_decode_record(body, n, &decoded));
    ltv_data_burst_frame_t f = {0};
    f.origin_id = decoded.origin_id; f.bundle_seq = decoded.bundle_seq;
    f.frag_total = decoded.frag_total; f.priority = decoded.priority;
    f.payload_len = decoded.payload_len;
    memcpy(f.payload, decoded.payload, decoded.payload_len);
    assert(ltv_store_import_cached(&store, &f, decoded.created_at_s));
    assert(ltv_store_import_cached(&store, &f, decoded.created_at_s));
    assert(ltv_store_count_active(&store, NULL) == 1u);
    assert(store.items[0].origin_id == 77u && store.items[0].bundle_seq == 900u);
    assert(store.items[0].sqlite_backed && store.items[0].created_at_s == 0x01020304u);
    assert(!ltv_store_import_cached(&store, &f, decoded.created_at_s + 1u));
    f.payload[0] ^= 1u;
    assert(!ltv_store_import_cached(&store, &f, decoded.created_at_s));
    assert(store.next_local_seq == 1u);
    printf("[PASS] Serial record identity and idempotent RAM cache admission\n");
}

static void test_tvbox_persistence_transaction(void)
{
    static ltv_bundle_store_t store;
    ltv_store_init(&store, 1u);
    ltv_tvb_persist_t tx;
    ltv_tvb_persist_init(&tx);

    ltv_data_burst_frame_t f = {0};
    f.origin_id = 77u; f.bundle_seq = 900u; f.frag_total = 1u;
    f.priority = LTV_PRIO_TELEMETRY_RECENT; f.payload_len = 3u;
    f.payload[0] = 0xAAu; f.payload[1] = 0u; f.payload[2] = 0xBBu;
    assert(ltv_store_ingest_burst_frame(&store, &f, 0u, NULL, NULL));
    f.bundle_seq = 901u;
    assert(ltv_store_ingest_burst_frame(&store, &f, 0u, NULL, NULL));
    f.bundle_seq = 902u;
    assert(ltv_store_import_cached(&store, &f, 1767225600u));

    uint8_t wire[LTV_TVB_MAX_COBS_FRAME], body[LTV_TVB_MAX_BODY_BYTES];
    uint8_t reply[LTV_TVB_RECORD_MAX_BYTES + 1u], kind, seq;
    size_t len, n;
    ltv_tvb_record_t rec;

    n = ltv_tvb_persist_next(&tx, &store, 0u, wire, sizeof(wire));
    assert(n && ltv_tvb_unpack_frame(wire, n, &kind, &seq, body, sizeof(body), &len));
    assert(kind == LTV_TVB_MSG_DURABLE_INGEST);
    assert(ltv_tvb_decode_record(body, len, &rec));
    assert(rec.origin_id == 77u && rec.bundle_seq == 900u && rec.created_at_s == 0u);
    assert(rec.payload_len == 3u && memcmp(rec.payload, f.payload, 3u) == 0);
    assert(!ltv_tvb_persist_next(&tx, &store, 1u, wire, sizeof(wire)));

    reply[0] = 1u;
    memcpy(reply + 1u, body, len);
    assert(!ltv_tvb_persist_receipt(&tx, &store, (uint8_t)(seq+1u), reply, len+1u, 2u));
    reply[len] ^= 1u;
    assert(!ltv_tvb_persist_receipt(&tx, &store, seq, reply, len+1u, 3u));
    reply[len] ^= 1u;
    reply[0] = 2u;
    assert(!ltv_tvb_persist_receipt(&tx, &store, seq, reply, len+1u, 4u));
    assert(!store.items[0].sqlite_backed && tx.waiting);
    reply[0] = 0u;
    assert(ltv_tvb_persist_receipt(&tx, &store, seq, reply, len+1u, 5u));
    assert(!store.items[0].sqlite_backed && !tx.waiting && tx.rejected == 1u);
    assert(!ltv_tvb_persist_next(&tx, &store, 6u, wire, sizeof(wire)));

    /* Negative record does not block following record. Simulate lost reply. */
    uint64_t now = 5u + LTV_TVB_PERSIST_RETRY_US;
    n = ltv_tvb_persist_next(&tx, &store, now, wire, sizeof(wire));
    assert(n && ltv_tvb_unpack_frame(wire, n, &kind, &seq, body, sizeof(body), &len));
    assert(ltv_tvb_decode_record(body, len, &rec) && rec.bundle_seq == 901u);
    reply[0] = 1u; memcpy(reply+1u, body, len);
    now += LTV_TVB_PERSIST_TIMEOUT_US;
    assert(!ltv_tvb_persist_receipt(&tx, &store, seq, reply, len+1u, now));
    assert(tx.timeouts == 1u && !store.items[1].sqlite_backed);
    assert(!ltv_tvb_persist_next(&tx, &store, now, wire, sizeof(wire)));

    /* Retry first and second records, skipping already committed 902. */
    now += LTV_TVB_PERSIST_RETRY_US;
    for (uint32_t expected = 900u; expected <= 901u; ++expected) {
        n = ltv_tvb_persist_next(&tx, &store, now, wire, sizeof(wire));
        assert(n && ltv_tvb_unpack_frame(wire, n, &kind, &seq, body, sizeof(body), &len));
        assert(ltv_tvb_decode_record(body, len, &rec) && rec.bundle_seq == expected);
        reply[0] = 1u; memcpy(reply+1u, body, len);
        assert(ltv_tvb_persist_receipt(&tx, &store, seq, reply, len+1u, ++now));
        assert(store.items[expected - 900u].sqlite_backed);
        assert(!ltv_tvb_persist_receipt(&tx, &store, seq, reply, len+1u, now));
    }
    assert(!ltv_tvb_persist_next(&tx, &store, now, wire, sizeof(wire)));
    assert(tx.confirmed == 2u && tx.requests == 4u);
    assert(ltv_store_count_active(&store, NULL) == 3u && store.stats_gateway_purged == 0u);
    assert(!store.items[0].delivered_to_gateway && !store.items[1].delivered_to_gateway);

    /* Positive receipt must not mark a modified/replacement live record. */
    ltv_store_init(&store, 1u);
    ltv_tvb_persist_init(&tx);
    f.bundle_seq = 903u;
    assert(ltv_store_ingest_burst_frame(&store, &f, 0u, NULL, NULL));
    n = ltv_tvb_persist_next(&tx, &store, 0u, wire, sizeof(wire));
    assert(n && ltv_tvb_unpack_frame(wire, n, &kind, &seq, body, sizeof(body), &len));
    reply[0] = 1u; memcpy(reply+1u, body, len);
    store.items[0].payload[0] ^= 1u;
    assert(!ltv_tvb_persist_receipt(&tx, &store, seq, reply, len+1u, 1u));
    assert(!store.items[0].sqlite_backed && tx.confirmed == 0u);

    printf("[PASS] Serial persistence receipt matching, timeout/retry, fairness and no custody\n");
}

static ltv_radio_status_t (*saved_cad)(ltv_radio_hal_t *, bool *);
static unsigned forced_busy;
static ltv_radio_status_t test_cad_busy(ltv_radio_hal_t *radio, bool *busy)
{
    if (forced_busy) {
        forced_busy--;
        *busy = true;
        return LTV_RADIO_OK;
    }
    return saved_cad(radio, busy);
}

static void test_session_turns_and_cad(void)
{
    static ltv_mock_air_medium_t air;
    static ltv_bundle_store_t a, b;
    static ltv_mock_radio_node_t ma, mb;
    ltv_radio_hal_t ra, rb;
    ltv_dtn_node_t na, nb;
    ltv_board_config_t board;
    ltv_lora_make_board_config(LTV_BOARD_PRESET_HELTEC_V4, &board);
    ltv_mock_air_init(&air, 12345u);
    assert(ltv_mock_radio_bind(&ra, &ma, &air, &board) == LTV_RADIO_OK);
    assert(ltv_mock_radio_bind(&rb, &mb, &air, &board) == LTV_RADIO_OK);
    ltv_store_init(&a, 1u); ltv_store_init(&b, 2u);
    ltv_dtn_node_cfg_t cfg = {0};
    ltv_lora_make_band_plan(board.band, true, &cfg.band_plan);
    cfg.max_burst_packets = 2u;
    cfg.beacon_interval_ms = 30000u;
    cfg.manual_beacons_only = true;
    cfg.expected_peer_id = 2u;
    cfg.node_id = 1u;
    assert(ltv_dtn_node_init(&na, &cfg, &ra, &a));
    cfg.node_id = 2u;
    cfg.expected_peer_id = 1u;
    cfg.max_burst_packets = 4u; /* negotiated down to 2 */
    assert(ltv_dtn_node_init(&nb, &cfg, &rb, &b));
    for (uint8_t k = 0; k < 5u; ++k)
        assert(ltv_store_enqueue_bundle(&b, 1u, 100u+k, &k, 1u, NULL));

    /* Empty initiator A sees B's beacon. B must get a turn. */
    assert(ltv_dtn_node_send_beacon(&nb, air.clock_us));
    ltv_dtn_node_tick(&na, air.clock_us);
    ltv_dtn_node_tick(&nb, air.clock_us);
    ltv_dtn_node_tick(&na, air.clock_us);
    assert(na.state == LTV_FSM_BURST_TX && na.planned_count == 0u);
    assert(na.session_max_burst == 2u && nb.session_max_burst == 2u);

    saved_cad = ra.cad_check; ra.cad_check = test_cad_busy; forced_busy = 1u;
    ltv_mock_air_advance_us(&air, 30000u);
    ltv_dtn_node_tick(&na, air.clock_us);
    assert(na.cad_deferrals == 1u && na.empty_turns_tx == 0u);
    uint64_t blocked_until = na.tx_not_before_us;
    ltv_dtn_node_tick(&na, air.clock_us);
    assert(na.empty_turns_tx == 0u && air.clock_us < blocked_until);
    ltv_mock_air_advance_us(&air, 250000u);
    for (unsigned k = 0; k < 600u; ++k) {
        ltv_dtn_node_tick(&na, air.clock_us);
        ltv_dtn_node_tick(&nb, air.clock_us);
        ltv_mock_air_advance_us(&air, 10000u);
    }
    assert(na.empty_turns_tx == 1u);
    assert(nb.data_packets_tx == 5u);
    assert(a.stats_rx_unique == 5u && ltv_store_count_active(&a, NULL) == 5u);
    assert(ltv_store_count_active(&b, NULL) == 5u);
    assert(na.state == LTV_FSM_DISCOVERY_LISTEN && nb.state == LTV_FSM_DISCOVERY_LISTEN);
    assert(b.stats_gateway_purged == 0u);
    for (size_t k = 0; k < LTV_STORE_MAX_ITEMS; ++k)
        assert(b.items[k].last_acked_peer == 0u);
    unsigned beacons_a = na.beacons_tx, beacons_b = nb.beacons_tx;
    ltv_mock_air_advance_us(&air, 40000000u);
    ltv_dtn_node_tick(&na, air.clock_us);
    ltv_dtn_node_tick(&nb, air.clock_us);
    assert(na.beacons_tx == beacons_a && nb.beacons_tx == beacons_b);
    printf("[PASS] Empty initiator, negotiated window, multiple bursts, CAD backoff, retained data and manual beacon suppression\n");
}

/* Controlled link fault injection: the sender still sees TxDone and the
 * airtime is modeled normally. Only the selected frame's delivery is lost. */
static ltv_radio_status_t (*fault_tx_original)(ltv_radio_hal_t *, const uint8_t *, uint8_t, uint32_t);
static uint8_t fault_type;
static int fault_slot;
static unsigned fault_remaining, fault_dropped;

static ltv_radio_status_t drop_selected_tx(ltv_radio_hal_t *radio, const uint8_t *wire,
                                           uint8_t len, uint32_t timeout)
{
    uint8_t type = ltv_wire_peek_type(wire, len);
    bool match = fault_remaining && type == fault_type;
    if (match && type == LTV_PKT_DATA_BURST && fault_slot >= 0) {
        ltv_data_burst_frame_t pkt;
        match = ltv_decode_data_burst(wire, len, &pkt) && pkt.slot_idx == (uint8_t)fault_slot;
    }
    if (!match) return fault_tx_original(radio, wire, len, timeout);
    ltv_mock_radio_node_t *m = (ltv_mock_radio_node_t *)radio->impl;
    uint32_t dst = 1u - m->node_index;
    uint16_t old = m->medium->loss_permille[m->node_index][dst];
    m->medium->loss_permille[m->node_index][dst] = 1000u;
    ltv_radio_status_t st = fault_tx_original(radio, wire, len, timeout);
    m->medium->loss_permille[m->node_index][dst] = old;
    fault_remaining--;
    fault_dropped++;
    return st;
}

typedef struct {
    ltv_mock_air_medium_t air;
    ltv_mock_radio_node_t ma, mb;
    ltv_radio_hal_t ra, rb;
    ltv_bundle_store_t a, b;
    ltv_dtn_node_t na, nb;
    ltv_dtn_node_cfg_t cfg;
} fault_fixture_t;

static void fault_fixture_init(fault_fixture_t *f)
{
    ltv_mock_air_init(&f->air, 123456u);
    ltv_board_config_t board;
    ltv_lora_make_board_config(LTV_BOARD_PRESET_HELTEC_V4, &board);
    assert(ltv_mock_radio_bind(&f->ra, &f->ma, &f->air, &board) == LTV_RADIO_OK);
    assert(ltv_mock_radio_bind(&f->rb, &f->mb, &f->air, &board) == LTV_RADIO_OK);
    ltv_store_init(&f->a, 1u); ltv_store_init(&f->b, 2u);
    memset(&f->cfg, 0, sizeof(f->cfg));
    ltv_lora_make_band_plan(board.band, true, &f->cfg.band_plan);
    f->cfg.max_burst_packets = 3u;
    f->cfg.beacon_interval_ms = 60000u;
    f->cfg.node_id = 1u;
    assert(ltv_dtn_node_init(&f->na, &f->cfg, &f->ra, &f->a));
    f->cfg.node_id = 2u;
    assert(ltv_dtn_node_init(&f->nb, &f->cfg, &f->rb, &f->b));
    for (uint8_t k = 0; k < 3u; ++k) {
        uint8_t data[] = {0xA0u, k, (uint8_t)(0xF0u+k)};
        assert(ltv_store_enqueue_bundle(&f->a, 1u, 100u+k, data, sizeof(data), NULL));
    }
    fault_remaining = 0u; fault_dropped = 0u;
}

static void fault_tick(fault_fixture_t *f)
{
    ltv_dtn_node_tick(&f->na, f->air.clock_us);
    ltv_dtn_node_tick(&f->nb, f->air.clock_us);
    ltv_mock_air_advance_us(&f->air, 10000u);
}

static void fault_start(fault_fixture_t *f)
{
    assert(ltv_dtn_node_send_beacon(&f->nb, f->air.clock_us));
    fault_tick(f);
    assert(f->na.state != LTV_FSM_DISCOVERY_LISTEN);
}

static void fault_run_until_idle(fault_fixture_t *f)
{
    for (unsigned k = 0; k < 1600u; ++k) {
        fault_tick(f);
        if (f->na.state == LTV_FSM_DISCOVERY_LISTEN &&
            f->nb.state == LTV_FSM_DISCOVERY_LISTEN) return;
    }
    assert(0 && "session did not terminate within test budget");
}

static void assert_fault_records(const fault_fixture_t *f)
{
    assert(ltv_store_count_active(&f->a, NULL) == 3u);
    assert(ltv_store_count_active(&f->b, NULL) == 3u);
    assert(f->a.stats_gateway_purged == 0u && f->b.stats_gateway_purged == 0u);
    for (uint32_t seq = 1u; seq <= 3u; ++seq) {
        unsigned matches = 0u;
        for (size_t k = 0; k < LTV_STORE_MAX_ITEMS; ++k) {
            const ltv_store_item_t *it = &f->b.items[k];
            if (!it->valid || it->origin_id != 1u || it->bundle_seq != seq) continue;
            assert(it->frag_idx == 0u && it->frag_total == 1u && it->payload_len == 3u);
            assert(it->payload[0] == 0xA0u && it->payload[1] == seq-1u &&
                it->payload[2] == 0xF0u+seq-1u);
            matches++;
        }
        assert(matches == 1u);
    }
}

static void test_deterministic_packet_losses(void)
{
    static fault_fixture_t f;
    /* Loss of a middle or final DATA: exactly one selective retransmission.
     * Final-frame loss exercises the inter-packet timeout partial SACK. */
    for (int slot = 1; slot <= 2; ++slot) {
        fault_fixture_init(&f);
        fault_tx_original = f.ra.transmit; f.ra.transmit = drop_selected_tx;
        fault_type = LTV_PKT_DATA_BURST; fault_slot = slot; fault_remaining = 1u;
        fault_start(&f);
        fault_run_until_idle(&f);
        assert(fault_dropped == 1u && f.na.data_packets_tx == 4u);
        assert(f.b.stats_rx_unique == 3u && f.b.stats_rx_duplicates == 0u);
        assert_fault_records(&f);
    }

    /* Entire burst lost: neither side may fabricate a receipt. A new
     * encounter can transfer all records without renumbering them. */
    fault_fixture_init(&f);
    fault_tx_original = f.ra.transmit; f.ra.transmit = drop_selected_tx;
    fault_type = LTV_PKT_DATA_BURST; fault_slot = -1; fault_remaining = 3u;
    fault_start(&f);
    fault_run_until_idle(&f);
    assert(fault_dropped == 3u && f.na.session_timeouts > 0u && f.nb.session_timeouts > 0u);
    assert(f.na.sacks_rx == 0u && ltv_store_count_active(&f.b, NULL) == 0u);
    assert(ltv_store_count_active(&f.a, NULL) == 3u);
    fault_start(&f);
    fault_run_until_idle(&f);
    assert_fault_records(&f);

    /* Lost SACK, then receiver reset before persistent commit: sender keeps
     * originals and can deliver again on the next contact. */
    fault_fixture_init(&f);
    fault_tx_original = f.rb.transmit; f.rb.transmit = drop_selected_tx;
    fault_type = LTV_PKT_SACK; fault_slot = -1; fault_remaining = 1u;
    fault_start(&f);
    fault_run_until_idle(&f);
    assert(fault_dropped == 1u && f.na.sacks_rx == 0u && f.na.session_timeouts > 0u);
    assert_fault_records(&f);
    ltv_store_init(&f.b, 2u);
    assert(ltv_dtn_node_init(&f.nb, &f.cfg, &f.rb, &f.b));
    fault_start(&f);
    fault_run_until_idle(&f);
    assert_fault_records(&f);
    printf("[PASS] Deterministic middle/final DATA loss, total burst loss, lost SACK and receiver reset\n");
}

static void inject_sack(fault_fixture_t *f, uint16_t peer, uint8_t flags,
                        uint32_t bitmap, bool bad_tag, bool late)
{
    ltv_sack_frame_t s = {0};
    s.session_id = f->na.session_id;
    s.responder_id = peer;
    s.burst_id = f->na.current_burst_id;
    s.sack_flags = flags;
    s.rx_bitmap = bitmap;
    s.recommended_sf = f->na.session_mod.sf;
    s.recommended_bw_khz = f->na.session_mod.bw_khz;
    s.auth_mac_tag = ltv_compute_sack_mac(f->na.cfg.network_psk, s.session_id,
        s.responder_id, s.burst_id, s.sack_flags, s.rx_bitmap);
    if (bad_tag) s.auth_mac_tag ^= 1u;
    uint8_t buf[32];
    size_t n = ltv_encode_sack(&s, buf, sizeof(buf));
    assert(n == 21u);
    /* Directly enqueue a test frame as if received by A on the data channel.
     * Isolates protocol validation from propagation and CAD behavior. */
    assert(f->ma.rx_count < LTV_MOCK_AIR_QUEUE_DEPTH);
    size_t tail = (f->ma.rx_head + f->ma.rx_count) % LTV_MOCK_AIR_QUEUE_DEPTH;
    ltv_mock_air_frame_t *frame = &f->ma.rx_fifo[tail];
    memset(frame, 0, sizeof(*frame));
    frame->src_index = 1u; frame->len = (uint8_t)n;
    memcpy(frame->data, buf, n); f->ma.rx_count++;
    uint64_t now = late ? f->na.state_deadline_us : f->air.clock_us;
    ltv_dtn_node_tick(&f->na, now);
}

static void test_sack_rejection(void)
{
    static fault_fixture_t f;
    fault_fixture_init(&f);
    fault_tx_original = f.rb.transmit; f.rb.transmit = drop_selected_tx;
    fault_type = LTV_PKT_SACK; fault_slot = -1; fault_remaining = 1u;
    fault_start(&f);
    for (unsigned k = 0; k < 600u && !fault_dropped; ++k) fault_tick(&f);
    assert(fault_dropped == 1u && f.na.state == LTV_FSM_WAIT_SACK);
    uint8_t flags = LTV_SACK_FLAG_VOLATILE_OK | LTV_SACK_FLAG_CONTINUE;
    inject_sack(&f, 3u, flags, 7u, false, false);
    inject_sack(&f, 2u, flags, 7u, true, false);
    inject_sack(&f, 2u, flags, 8u, false, false);
    inject_sack(&f, 2u, flags | LTV_SACK_FLAG_TURN_HANDOFF, 7u, false, false);
    inject_sack(&f, 2u, flags | LTV_SACK_FLAG_GATEWAY_CUSTODY, 7u, false, false);
    inject_sack(&f, 2u, flags | 0x80u, 7u, false, false);
    assert(f.na.sacks_rx == 0u && f.na.state == LTV_FSM_WAIT_SACK);
    for (size_t k = 0; k < 3u; ++k) assert(f.a.items[k].last_acked_peer == 0u);
    inject_sack(&f, 2u, flags, 7u, false, true);
    assert(f.na.state == LTV_FSM_DISCOVERY_LISTEN && f.na.sacks_rx == 0u);
    assert_fault_records(&f);
    printf("[PASS] Wrong peer/tag/bitmap, contradictory flags, custody, reserved flags and expired SACK rejected\n");
}

static void test_wire_strict_lengths(void)
{
    uint8_t w[256];
    ltv_data_burst_frame_t data = {0}, out;
    data.session_id = 1u; data.burst_id = 1u; data.origin_id = 1u;
    data.bundle_seq = 1u; data.frag_total = 1u; data.payload_len = 1u;
    size_t n = ltv_encode_data_burst(&data, w, sizeof(w));
    assert(n == 16u && ltv_decode_data_burst(w, n, &out));
    assert(!ltv_decode_data_burst(w, n-1u, &out));
    w[n] = 0u;
    assert(!ltv_decode_data_burst(w, n+1u, &out));
    w[4] = 0u;
    assert(!ltv_decode_data_burst(w, n, &out));
    w[4] = 1u; w[13] = 0u;
    assert(!ltv_decode_data_burst(w, n, &out));
    data.frag_idx = 1u;
    assert(!ltv_encode_data_burst(&data, w, sizeof(w)));

    ltv_handshake_frame_t hs = {0}, dh;
    hs.pkt_type = LTV_PKT_HS_OFFER;
    hs.src_id = 1u; hs.dst_id = 2u; hs.session_id = 1u;
    hs.negotiated_sf = 7u; hs.negotiated_bw_khz = 500u; hs.negotiated_cr_denom = 5u;
    hs.max_burst_packets = 3u;
    n = ltv_encode_handshake(&hs, w, sizeof(w));
    assert(n && ltv_decode_handshake(w, n, &dh));
    w[n] = 0u;
    assert(!ltv_decode_handshake(w, n+1u, &dh));
    assert(!ltv_decode_handshake(w, n-1u, &dh));
    w[11] = 3u;
    assert(!ltv_decode_handshake(w, n, &dh));
    w[11] = 2u; w[13] = 0u;
    assert(!ltv_decode_handshake(w, n, &dh));

    ltv_beacon_frame_t b = {0}, db;
    b.src_id = 1u;
    n = ltv_encode_beacon(&b, w, sizeof(w));
    assert(n == 17u && ltv_decode_beacon(w, n, &db));
    w[n] = 0u;
    assert(!ltv_decode_beacon(w, n+1u, &db));

    ltv_sack_frame_t s = {0}, ds;
    s.session_id = 1u; s.responder_id = 2u; s.burst_id = 1u;
    s.recommended_bw_khz = 500u; s.recommended_sf = 7u;
    n = ltv_encode_sack(&s, w, sizeof(w));
    assert(n == 21u && ltv_decode_sack(w, n, &ds));
    w[n] = 0u;
    assert(!ltv_decode_sack(w, n+1u, &ds));
    w[15] |= 0x10u;
    assert(!ltv_decode_sack(w, n, &ds));
    printf("[PASS] Strict frame length, identity and negotiated field validation\n");
}

static void test_standard_hmac(void)
{
    /* RFC 4231 test cases 1 and 2. Independent full known-answer values. */
    const uint8_t expected1[32] = {
        0xb0,0x34,0x4c,0x61,0xd8,0xdb,0x38,0x53,0x5c,0xa8,0xaf,0xce,0xaf,0x0b,0xf1,0x2b,
        0x88,0x1d,0xc2,0x00,0xc9,0x83,0x3d,0xa7,0x26,0xe9,0x37,0x6c,0x2e,0x32,0xcf,0xf7
    };
    const uint8_t expected2[32] = {
        0x5b,0xdc,0xc1,0x46,0xbf,0x60,0x75,0x4e,0x6a,0x04,0x24,0x26,0x08,0x95,0x75,0xc7,
        0x5a,0x00,0x3f,0x08,0x9d,0x27,0x39,0x83,0x9d,0xec,0x58,0xb9,0x64,0xec,0x38,0x43
    };
    uint8_t key1[20], out[32];
    memset(key1, 0x0b, sizeof(key1));
    assert(ltv_auth_hmac_sha256(key1, sizeof(key1), (const uint8_t *)"Hi There", 8u, out));
    assert(memcmp(out, expected1, sizeof(out)) == 0);
    assert(ltv_auth_hmac_sha256((const uint8_t *)"Jefe", 4u,
        (const uint8_t *)"what do ya want for nothing?", 28u, out));
    assert(memcmp(out, expected2, sizeof(out)) == 0);
    uint8_t key[32], other[32], tag[16], changed[16];
    memset(key, 0xA5, sizeof(key)); memcpy(other, key, sizeof(key)); other[0] ^= 1u;
    uint8_t payload[] = {0,1,2,0,255};
    assert(ltv_auth_tag(key, payload, sizeof(payload), tag));
    assert(ltv_auth_hmac_sha256(key, sizeof(key), payload, sizeof(payload), out));
    assert(memcmp(out, tag, sizeof(tag)) == 0);
    assert(ltv_auth_verify(key, payload, sizeof(payload), tag));
    assert(!ltv_auth_verify(other, payload, sizeof(payload), tag));
    assert(!ltv_auth_verify(key, payload, sizeof(payload)-1u, tag));
    payload[0] ^= 1u;
    assert(!ltv_auth_verify(key, payload, sizeof(payload), tag));
    payload[0] ^= 1u;
    memcpy(changed, tag, sizeof(tag)); changed[15] ^= 1u;
    assert(!ltv_auth_verify(key, payload, sizeof(payload), changed));
    assert(ltv_auth_tag(key, NULL, 0u, changed));
    assert(ltv_auth_verify(key, NULL, 0u, changed));
    assert(!ltv_auth_tag(NULL, payload, sizeof(payload), changed));
    for (size_t i=0; i<sizeof(changed); ++i) assert(changed[i] == 0u);
    assert(!ltv_auth_verify(NULL, payload, sizeof(payload), tag));
    assert(!ltv_auth_verify(key, NULL, 1u, tag));
    assert(!ltv_auth_verify(key, payload, sizeof(payload), NULL));
    printf("[PASS] Standard HMAC-SHA256 RFC4231 vectors, truncation, negative verification and invalid inputs\n");
}

static void test_auth_sessions(void)
{
    ltv_auth_session_t a={0}, b={0}, reboot={0};
    uint8_t key[32], wrong[32], ni[16], nr[16], nr2[16];
    for (uint8_t k=0;k<32u;++k) key[k]=k;
    memcpy(wrong,key,32u); wrong[31]^=1u;
    for (uint8_t k=0;k<16u;++k) {ni[k]=k+1u; nr[k]=k+17u; nr2[k]=k+33u;}
    uint8_t offer[16], accept[16], confirm[16], tag[16], saved[16], bad[16];
    const uint8_t offer_ref[16]={0xf6,0xc7,0xd5,0xe6,0x00,0x22,0x1a,0xe1,0x76,0x76,0x02,0x7d,0xbb,0x30,0x79,0x45};
    const uint8_t accept_ref[16]={0xfa,0x21,0x4c,0x0f,0xfa,0xad,0x36,0x0e,0x02,0x82,0x88,0x49,0xcb,0x23,0xe4,0x23};
    const uint8_t confirm_ref[16]={0x30,0xbc,0x38,0x36,0xc2,0x35,0x52,0xb6,0x1c,0x6e,0xd3,0xea,0xe5,0x49,0xcd,0x49};
    const uint8_t frame_ref[16]={0x4c,0xd1,0xbb,0xb2,0x54,0xa2,0x84,0x97,0xe5,0xc2,0x7a,0x7e,0x04,0x2c,0x84,0x91};
    uint8_t body[]={0,1,2,0,255};
    uint32_t ctr=0u;
    assert(!ltv_auth_seal(&a,body,sizeof(body),&ctr,tag));
    assert(ltv_auth_begin(&a,key,1,2,0xF007,ni,offer));
    assert(memcmp(offer,offer_ref,16u)==0 && a.phase==LTV_AUTH_WAIT_ACCEPT);
    assert(!ltv_auth_reply(&b,wrong,1,2,0xF007,ni,offer,nr,accept));
    assert(!ltv_auth_reply(&b,key,1,3,0xF007,ni,offer,nr,accept));
    assert(!ltv_auth_reply(&b,key,1,2,0xF008,ni,offer,nr,accept));
    assert(!ltv_auth_reply(&b,key,1,2,0xF007,ni,offer,ni,accept));
    assert(ltv_auth_reply(&b,key,1,2,0xF007,ni,offer,nr,accept));
    assert(memcmp(accept,accept_ref,16u)==0 && b.phase==LTV_AUTH_WAIT_CONFIRM);
    assert(!ltv_auth_open(&b,1,body,sizeof(body),frame_ref));
    assert(!ltv_auth_seal(&b,body,sizeof(body),&ctr,tag));
    assert(!ltv_auth_accept(&a,key,nr2,accept,confirm));
    assert(!ltv_auth_accept(&a,wrong,nr,accept,confirm));
    assert(a.phase==LTV_AUTH_WAIT_ACCEPT);
    assert(ltv_auth_accept(&a,key,nr,accept,confirm));
    assert(memcmp(confirm,confirm_ref,16u)==0);
    memcpy(bad,confirm,16u); bad[0]^=1u;
    assert(!ltv_auth_confirm(&b,bad) && b.phase==LTV_AUTH_WAIT_CONFIRM);
    assert(ltv_auth_confirm(&b,confirm));
    assert(!ltv_auth_confirm(&b,confirm));
    assert(memcmp(a.tx_key,b.rx_key,32u)==0 && memcmp(a.rx_key,b.tx_key,32u)==0);
    assert(memcmp(a.tx_key,a.rx_key,32u)!=0);
    assert(ltv_auth_seal(&a,body,sizeof(body),&ctr,tag) && ctr==1u);
    assert(memcmp(tag,frame_ref,16u)==0);
    memcpy(saved,tag,16u);
    assert(!ltv_auth_open(&a,ctr,body,sizeof(body),tag)); /* reflection */
    assert(!ltv_auth_open(&b,UINT32_MAX,body,sizeof(body),tag));
    assert(!ltv_auth_open(&b,2u,body,sizeof(body),tag));
    assert(b.rx_highest==0u);
    body[2]^=1u;
    assert(!ltv_auth_open(&b,ctr,body,sizeof(body),tag));
    body[2]^=1u;
    assert(!ltv_auth_open(&b,ctr,body,sizeof(body)-1u,tag));
    assert(ltv_auth_open(&b,ctr,body,sizeof(body),tag));
    assert(!ltv_auth_open(&b,ctr,body,sizeof(body),tag));
    assert(ltv_auth_seal(&b,body,sizeof(body),&ctr,tag) && ctr==1u);
    assert(ltv_auth_open(&a,ctr,body,sizeof(body),tag));
    assert(ltv_auth_seal(&a,body,sizeof(body),&ctr,tag) && ctr==2u);
    memcpy(bad,tag,16u);
    assert(ltv_auth_seal(&a,body,sizeof(body),&ctr,tag) && ctr==3u);
    assert(ltv_auth_open(&b,ctr,body,sizeof(body),tag));
    assert(!ltv_auth_open(&b,2u,body,sizeof(body),bad)); /* lost/reordered */
    assert(!ltv_auth_open(&b,0u,body,sizeof(body),tag));
    assert(!ltv_auth_seal(&a,body,256u,&ctr,tag) && a.tx_counter==3u);
    assert(!ltv_auth_seal(&a,NULL,1u,&ctr,tag) && a.tx_counter==3u);
    a.tx_counter=UINT32_MAX-1u;
    assert(ltv_auth_seal(&a,body,sizeof(body),&ctr,tag) && ctr==UINT32_MAX);
    assert(ltv_auth_open(&b,ctr,body,sizeof(body),tag));
    assert(!ltv_auth_seal(&a,body,sizeof(body),&ctr,tag) && ctr==0u);
    /* Responder reboot with same IDs/session ID and replayed old offer.
     * Fresh responder nonce prevents old confirm/data activation. */
    assert(ltv_auth_reply(&reboot,key,1,2,0xF007,ni,offer,nr2,accept));
    assert(!ltv_auth_confirm(&reboot,confirm));
    assert(!ltv_auth_open(&reboot,1,body,sizeof(body),saved));
    /* Fresh initiator nonce prevents an old ACCEPT being reused. */
    assert(ltv_auth_begin(&a,key,1,2,0xF007,nr2,offer));
    assert(!ltv_auth_accept(&a,key,nr,accept_ref,confirm));
    ltv_auth_session_reset(&a); ltv_auth_session_reset(&b);
    ltv_auth_session_reset(&reboot);
    const uint8_t *bytes=(const uint8_t *)&b;
    for (size_t k=0;k<sizeof(b);++k) assert(bytes[k]==0u);
    uint8_t zero[32]={0};
    assert(!ltv_auth_begin(&a,zero,1,2,1,ni,offer));
    assert(!ltv_auth_begin(&a,key,1,1,1,ni,offer));
    assert(!ltv_auth_begin(&a,key,1,2,0,ni,offer));
    assert(!ltv_auth_begin(&a,key,1,2,1,zero,offer));
    printf("[PASS] Authenticated session proof vectors, direction separation, tamper/replay, loss, reboot and counter exhaustion\n");
}

void test_auth_wire_v4(void);
void test_auth_handshake_v4(void);
void test_auth_fragment_v4(void);
void test_auth_burst_v4(void);
void test_auth_radio_v4(void);
void test_auth_radio_faults_v4(void);
void test_auth_peers_v4(void);
void test_auth_auto_v4(void);
void test_auth_network_v4(void);
void test_auth_v4_persistence(void);
void test_auth_auto_faults_v4(void);

int main(void)
{
    test_standard_hmac();
    test_auth_sessions();
    test_auth_wire_v4();
    test_auth_handshake_v4();
    test_auth_fragment_v4();
    test_auth_burst_v4();
    printf("=== Running LoRa-TvBox C Host Test Suite ===\n");
    test_board_presets_and_toa();
    test_sx1262_and_sx1278_drivers();
    test_telemetry_truncation_and_delta_chunk();
    run_end_to_end_dtn_network_test(LTV_BOARD_PRESET_HELTEC_V4, "Heltec LoRa V4 915-928 MHz BW500 SF7");
    run_end_to_end_dtn_network_test(LTV_BOARD_PRESET_ESP32_RA02_433, "Bench ESP32 + RA-02 433 MHz");
    test_tvbox_cobs_bridge();
    test_store_fail_closed();
    test_identity_cache_import();
    test_tvbox_persistence_transaction();
    test_session_turns_and_cad();
    test_deterministic_packet_losses();
    test_sack_rejection();
    test_wire_strict_lengths();
    test_auth_radio_v4();
    test_auth_radio_faults_v4();
    test_auth_peers_v4();
    test_auth_auto_v4();
    test_auth_network_v4();
    test_auth_v4_persistence();
    test_auth_auto_faults_v4();
    printf("=== ALL C HOST TESTS PASSED ===\n");
    return 0;
}
