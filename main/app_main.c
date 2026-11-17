#include <inttypes.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_idf_version.h"
#include "esp_system.h"
#include "esp_log.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ra02_radio.h"
#include "link_packet.h"
#include "bench_tx_plan.h"
#include "bench_tx_fsm.h"
#include "bench_rf_gate.h"

static const char *TAG = "ltv_bench";

void app_main(void)
{
#if defined(CONFIG_LTV_ROLE_NODE_B)
    const char *role = "NODE_B";
    const uint16_t peer_id = 1u;
#else
    const char *role = "NODE_A";
    const uint16_t peer_id = 2u;
#endif
    ESP_LOGI(TAG, "LoRa-TvBox RA-02 bench / stage 2B.2E (RF preflight gate, TX locked)");
    ESP_LOGI(TAG, "ESP-IDF=%s, target=esp32, role=%s, node_id=%d, expected_peer=%u",
             esp_get_idf_version(), role, CONFIG_LTV_NODE_ID, (unsigned)peer_id);
    ESP_LOGW(TAG, "RF TX DISABLED: TX FIFO staging only; no PA or TX mode");
    /* Encode a sample transmission entirely in memory; no radio TX API exists.
     * The RF gate remains closed even though packet bytes and nominal airtime
     * can be prepared deterministically. */
    ltv_bench_tx_plan_t dry_run = {0};
    uint8_t dry_run_frame[LTV_LINK_FRAME_MAX] = {0};
    size_t dry_run_length = 0u;
    if (ltv_bench_tx_plan_make((uint16_t)CONFIG_LTV_NODE_ID, 3u, 2000u, &dry_run) &&
        ltv_bench_tx_frame(&dry_run, 0u, dry_run_frame,
                           sizeof(dry_run_frame), &dry_run_length)) {
        ESP_LOGW(TAG, "TX LOCKED (DRY RUN): frames=%u frame_bytes=%u spacing=%" PRIu32
                 "ms nominal_toa_each=%" PRIu32 "us total=%" PRIu32 "us",
                 (unsigned)dry_run.packet_count, (unsigned)dry_run_length,
                 dry_run.interval_ms, dry_run.estimated_airtime_us_per_packet,
                 dry_run.estimated_airtime_us_total);
    } else {
        ESP_LOGE(TAG, "Offline link plan rejected: check bench node identity");
    }
    /* A real device can initialize and inspect the TX state machine, but the
     * firmware build contains no entrypoint for arming/issuing packets.
     * Only native host simulation may advance beyond LOCKED. */
    ltv_bench_tx_fsm_t tx_fsm = {0};
    if (ltv_bench_tx_fsm_init(&tx_fsm, &dry_run) &&
        ltv_bench_tx_fsm_tick(&tx_fsm, 0u) == LTV_TX_LOCKED) {
        ESP_LOGW(TAG, "TX FSM LOCKED (NO RF): planned=%u issued=%u completed=%u",
                 (unsigned)tx_fsm.plan.packet_count,
                 (unsigned)tx_fsm.issued,
                 (unsigned)tx_fsm.completed);
    } else {
        ESP_LOGE(TAG, "TX FSM preparation rejected, RF remains disabled");
    }
    /* Evidence is intentionally zero-initialized: no measured RF data or
     * operational authorization has been provided to this firmware.
     * Even an eventual READY_FOR_HUMAN_REVIEW cannot arm radio transmission.
     */
    const ltv_bench_rf_evidence_t rf_evidence = {0};
    int32_t upper_eirp_tenth_dbm = 0;
    const ltv_bench_rf_gate_result_t rf_preflight =
        ltv_bench_rf_gate_evaluate(&rf_evidence, &upper_eirp_tenth_dbm);
    if (rf_preflight != LTV_RF_GATE_BLOCKED_EVIDENCE) {
        ESP_LOGE(TAG, "RF preflight unexpected status=%d; TX remains disabled",
                 (int)rf_preflight);
        return;
    }
    ESP_LOGW(TAG, "RF PREFLIGHT BLOCKED: missing measured/documented evidence; TX DISABLED");

    ESP_LOGI(TAG, "Radio SX1278/RA-02: SCK=%d MISO=%d MOSI=%d NSS=%d RESET=%d DIO0=%d SPI=%d Hz",
             CONFIG_LTV_RA02_SCK_GPIO, CONFIG_LTV_RA02_MISO_GPIO,
             CONFIG_LTV_RA02_MOSI_GPIO, CONFIG_LTV_RA02_NSS_GPIO,
             CONFIG_LTV_RA02_RESET_GPIO, CONFIG_LTV_RA02_DIO0_GPIO,
             CONFIG_LTV_RA02_SPI_CLOCK_HZ);

    uint8_t version = 0u;
    esp_err_t ret = ra02_radio_probe(&version);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "RA-02 probe FAILED: RegVersion=0x%02x reason=%s", version,
                 esp_err_to_name(ret));
        ra02_radio_deinit();
        return;
    }
    ESP_LOGI(TAG, "RA-02 SPI probe OK: RegVersion(0x42)=0x%02x", version);

    uint8_t mode = 0u;
    ret = ra02_radio_enter_lora_standby(&mode);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "LoRa standby transition FAILED: %s", esp_err_to_name(ret));
        ra02_radio_deinit();
        return;
    }
    ESP_LOGI(TAG, "LoRa standby OK: RegOpMode(0x01)=0x%02x", mode);

    uint32_t frequency_hz = 0u;
    ret = ra02_radio_prepare_receive(&frequency_hz);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "RX profile failed: %s", esp_err_to_name(ret));
        ra02_radio_deinit();
        return;
    }
    ESP_LOGI(TAG, "RX profile OK: center=%" PRIu32 " Hz, BW=125k SF7 CR4/5 CRC=ON",
             frequency_hz);
    ret = ra02_radio_start_receive();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "RX start failed: %s", esp_err_to_name(ret));
        ra02_radio_deinit();
        return;
    }
    ESP_LOGI(TAG, "RX continuous OK: RegOpMode(0x01)=0x8D; TX DISABLED");

    ltv_link_tracker_t tracker = {.expected_peer_id = peer_id};
    uint32_t crc_errors = 0u, invalid_lengths = 0u, malformed = 0u;
    uint32_t unexpected_peer = 0u, radio_timeouts = 0u;
    uint8_t frame_buffer[RA02_RX_FRAME_MAX];
    bool radio_error = false;

    /* 10 s receive-only window, polling the IRQ register every 20 ms.
     * No packets are expected until an independently authorized transmitter
     * is present. This is not a substitute for a queued IRQ handler.
     */
    for (unsigned tick = 0; tick < 500u; ++tick) {
        vTaskDelay(pdMS_TO_TICKS(20));
        ra02_radio_rx_event_t event = {0};
        ret = ra02_radio_poll_frame(frame_buffer, sizeof(frame_buffer), &event);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "RX poll failed: %s", esp_err_to_name(ret));
            radio_error = true;
            break;
        }
        switch (event.kind) {
        case RA02_RX_FRAME: {
            ltv_link_packet_t packet = {0};
            const ltv_link_decode_result_t decoded =
                ltv_link_packet_decode(frame_buffer, event.length, &packet);
            if (decoded != LTV_LINK_DECODE_OK) {
                ++malformed;
                ESP_LOGW(TAG, "RX LoRa CRC OK but experimental link frame invalid (code=%d)",
                         (int)decoded);
                break;
            }
            const ltv_link_track_result_t observed =
                ltv_link_tracker_observe(&tracker, &packet);
            if (observed == LTV_LINK_TRACK_UNEXPECTED_PEER) {
                ++unexpected_peer;
                ESP_LOGW(TAG, "RX link frame from unexpected sender=%u", (unsigned)packet.sender_id);
            } else if (observed == LTV_LINK_TRACK_DUPLICATE_OR_OLD) {
                ESP_LOGW(TAG, "RX duplicate/old peer=%u seq=%" PRIu32,
                         (unsigned)packet.sender_id, packet.sequence);
            } else {
                ESP_LOGI(TAG, "RX valid peer=%u seq=%" PRIu32 " size=%u RSSI_q4=%d SNR_q4=%d",
                         (unsigned)packet.sender_id, packet.sequence,
                         (unsigned)event.length, (int)event.rssi_q4,
                         (int)event.snr_q4);
            }
            break;
        }
        case RA02_RX_CRC_ERROR: ++crc_errors; break;
        case RA02_RX_BAD_LENGTH: ++invalid_lengths; break;
        case RA02_RX_TIMEOUT: ++radio_timeouts; break;
        case RA02_RX_NO_EVENT: default: break;
        }
        if ((tick + 1u) % 50u == 0u) {
            ESP_LOGI(TAG, "RX listening: %u/10 s, valid=%" PRIu32 " CRC_fail=%" PRIu32,
                     (tick + 1u) / 50u, tracker.accepted, crc_errors);
        }
    }
    ret = ra02_radio_stop_receive();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "RX stop failed: %s", esp_err_to_name(ret));
        radio_error = true;
    } else {
        ESP_LOGI(TAG, "RX stopped: LoRa standby restored");
    }
    /* Exercise the FIFO after RX has stopped, still in LoRa standby.
     * This only performs SPI FIFO writes/reads; no RF emission. */
    if (ret == ESP_OK && dry_run_length != 0u) {
        size_t verified = 0u;
        const esp_err_t stage = ra02_radio_stage_tx_fifo(
            dry_run_frame, dry_run_length, &verified);
        if (stage == ESP_OK) {
            ESP_LOGI(TAG, "TX FIFO STAGED (NO RF): bytes=%u readback=PASS standby=0x89",
                     (unsigned)verified);
        } else {
            ESP_LOGE(TAG, "TX FIFO STAGING FAILED: %s", esp_err_to_name(stage));
            radio_error = true;
        }
    } else {
        ESP_LOGW(TAG, "TX FIFO staging skipped: RX not stopped or frame unavailable");
    }
    ESP_LOGI(TAG, "RX summary: accepted=%" PRIu32 " duplicate_or_old=%" PRIu32
             " skipped_estimate=%" PRIu32 " CRC_fail=%" PRIu32
             " bad_length=%" PRIu32 " malformed=%" PRIu32
             " unexpected_peer=%" PRIu32 " timeout=%" PRIu32 " radio_error=%d",
             tracker.accepted, tracker.duplicate_or_old,
             tracker.skipped_sequences, crc_errors, invalid_lengths,
             malformed, unexpected_peer, radio_timeouts, radio_error ? 1 : 0);
    ra02_radio_deinit();
}
