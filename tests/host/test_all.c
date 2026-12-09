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
    uint32_t spi_calls;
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
        if (tx[0] == 0x0Du && len >= 4u) {
            uint16_t addr = (uint16_t)(((uint16_t)tx[1] << 8) | tx[2]);
            if (addr == 0x0889u) c->regs_126x_tx_mod = tx[3];
            if (addr == 0x08ACu) c->regs_126x_rx_gain = tx[3];
        } else if (tx[0] == 0x1Du && len >= 5u && rx) {
            uint16_t addr = (uint16_t)(((uint16_t)tx[1] << 8) | tx[2]);
            if (addr == 0x0889u) rx[4] = c->regs_126x_tx_mod;
        } else if (tx[0] == 0x12u && len >= 4u && rx) {
            /* Return TxDone (bit 0) + CadDone (bit 7) */
            rx[2] = 0x00u;
            rx[3] = 0x81u;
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
    cfg.node_id = 1u;
    assert(ltv_dtn_node_init(&na, &cfg, &ra, &a));
    cfg.node_id = 2u;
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
    printf("[PASS] Empty initiator, negotiated window, multiple bursts, CAD backoff and retained data\n");
}

int main(void)
{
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
    printf("=== ALL C HOST TESTS PASSED ===\n");
    return 0;
}
