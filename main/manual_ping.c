/* Opt-in physical bench test. The production build compiles no TX path. */
#include "sdkconfig.h"
#if defined(CONFIG_LTV_MANUAL_RF_PING)

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/uart.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ra02_manual_tx.h"
#include "ra02_radio.h"
#include "ra02_rx_adapter.h"
#include "bench_tx_plan.h"
#include "link_rx.h"

static const char *TAG = "ltv_manual_ping";
#define MANUAL_LISTEN_MS (180000u)
#define MANUAL_POLL_MS (20u)

typedef struct {
    char line[12];
    size_t used;
} manual_serial_t;

static bool manual_command_pending(manual_serial_t *input)
{
    uint8_t ch = 0u;
    while (uart_read_bytes(UART_NUM_0, &ch, 1u, 0u) == 1) {
        if (ch == '\n' || ch == '\r') {
            if (input->used == 0u) continue;
            const size_t n = input->used;
            input->line[n] = (char)ch;
            input->used = 0u;
            if (ra02_manual_tx_is_command(input->line, n + 1u)) return true;
            ESP_LOGW(TAG, "Ignored serial command; type exactly PING + Enter");
            continue;
        }
        if (input->used + 1u >= sizeof(input->line)) {
            input->used = 0u;
            ESP_LOGW(TAG, "Serial command too long; discarded");
            continue;
        }
        input->line[input->used++] = (char)ch;
    }
    return false;
}

static esp_err_t manual_send_one_ping(uint16_t local_id)
{
    ltv_bench_tx_plan_t plan = {0};
    uint8_t frame[LTV_LINK_FRAME_MAX] = {0};
    size_t length = 0u;
    if (!ltv_bench_tx_plan_make(local_id, 1u, 2000u, &plan) ||
        !ltv_bench_tx_frame(&plan, 0u, frame, sizeof(frame), &length)) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t ret = ra02_radio_stop_receive();
    if (ret != ESP_OK) return ret;

    size_t verified = 0u;
    ret = ra02_radio_stage_tx_fifo(frame, length, &verified);
    if (ret != ESP_OK) return ret;
    ESP_LOGI(TAG, "TX FIFO verified: %u bytes; attempting ONE manual PING", (unsigned)verified);
    ret = ra02_radio_manual_tx_begin();
    if (ret != ESP_OK) return ret;

    bool done = false;
    for (unsigned waited = 0u; waited < RA02_MANUAL_TX_TIMEOUT_MS;
         waited += MANUAL_POLL_MS) {
        vTaskDelay(pdMS_TO_TICKS(MANUAL_POLL_MS));
        ret = ra02_radio_manual_tx_poll(&done);
        if (ret != ESP_OK || done) break;
    }
    const esp_err_t standby = ra02_radio_manual_tx_stop();
    if (standby != ESP_OK) {
        ESP_LOGE(TAG, "TX STOP/standby failed: %s", esp_err_to_name(standby));
        return standby;
    }
    if (ret != ESP_OK) return ret;
    if (!done) return ESP_ERR_TIMEOUT;
    ESP_LOGI(TAG, "PHYSICAL TxDone: PING sent, bytes=%u, no retry", (unsigned)length);
    return ESP_OK;
}

void ltv_manual_ping_run(void)
{
#if defined(CONFIG_LTV_ROLE_NODE_B)
    const uint16_t peer = 1u;
    const char *role = "NODE_B";
#else
    const uint16_t peer = 2u;
    const char *role = "NODE_A";
#endif
    const uint16_t local_id = CONFIG_LTV_NODE_ID;
    ESP_LOGW(TAG, "MANUAL RF TEST IMAGE: %s id=%u expected_peer=%u", role,
             (unsigned)local_id, (unsigned)peer);
    ESP_LOGW(TAG, "NO TX AT BOOT; only exact UART0 PING + Enter; at most one TX per boot");
    ESP_LOGW(TAG, "PA_BOOST nominal +2 dBm conducted, NOT measured EIRP/compliance");
    if ((local_id != 1u && local_id != 2u) || local_id == peer) {
        ESP_LOGE(TAG, "Wrong node identity; refusing RF test");
        return;
    }

    uint8_t version = 0u;
    uint8_t mode = 0u;
    uint32_t frequency = 0u;
    esp_err_t ret = ra02_radio_probe(&version);
    if (ret != ESP_OK) goto cleanup_radio;
    ret = ra02_radio_enter_lora_standby(&mode);
    if (ret != ESP_OK) goto cleanup_radio;
    ret = ra02_radio_prepare_receive(&frequency);
    if (ret != ESP_OK) goto cleanup_radio;
    if (version != 0x12u || mode != 0x89u || frequency != 433920000u) {
        ESP_LOGE(TAG, "Unexpected SX1278 identity or RF profile; no TX");
        goto cleanup_radio;
    }
    ret = ra02_radio_start_receive();
    if (ret != ESP_OK) goto cleanup_radio;

    /* USB UART0 is the only trigger: no Wi-Fi, timer or task calls TX. */
    ret = uart_driver_install(UART_NUM_0, 256, 0, 0, NULL, 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "UART0 RX unavailable, manual trigger disabled: %s",
                 esp_err_to_name(ret));
        goto cleanup_radio;
    }
    (void)uart_flush_input(UART_NUM_0);
    ESP_LOGI(TAG, "Listening at 433.920 MHz (RX continuous). Type PING + Enter when ready.");
    ltv_link_rx_t rx = {0};
    if (!ltv_link_rx_init(&rx, peer)) goto cleanup_uart;
    manual_serial_t serial = {0};
    bool tx_attempted = false;
    for (unsigned elapsed = 0u; elapsed < MANUAL_LISTEN_MS;
         elapsed += MANUAL_POLL_MS) {
        vTaskDelay(pdMS_TO_TICKS(MANUAL_POLL_MS));
        if (!tx_attempted && manual_command_pending(&serial)) {
            tx_attempted = true; /* never retry on error or repeated UART input */
            ESP_LOGW(TAG, "Manual command accepted; issuing single RF frame");
            ret = manual_send_one_ping(local_id);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "Manual RF attempt failed: %s; no retry",
                         esp_err_to_name(ret));
                break;
            }
            ret = ra02_radio_start_receive();
            if (ret != ESP_OK) break;
            ESP_LOGI(TAG, "Back in RX; other PING commands ignored until reboot");
        }
        uint8_t buffer[RA02_RX_FRAME_MAX] = {0};
        ra02_radio_rx_event_t event = {0};
        ret = ra02_radio_poll_frame(buffer, sizeof(buffer), &event);
        if (ret != ESP_OK) break;
        ltv_radio_event_t translated = {0};
        ltv_link_rx_outcome_t outcome = {0};
        if (!ra02_rx_translate(event.kind, buffer, event.length,
                               event.rssi_q4, event.snr_q4, &translated) ||
            !ltv_link_rx_ingest(&rx, &translated, &outcome)) {
            ret = ESP_ERR_INVALID_RESPONSE;
            break;
        }
        if (outcome.result == LTV_RX_ACCEPTED) {
            ESP_LOGI(TAG, "PHYSICAL RxDone: VALID peer=%u seq=%" PRIu32
                     " bytes=%u RSSI_q4=%d SNR_q4=%d",
                     (unsigned)outcome.packet.sender_id, outcome.packet.sequence,
                     (unsigned)outcome.length, (int)outcome.rssi_q4, (int)outcome.snr_q4);
        } else if (outcome.result != LTV_RX_NONE) {
            ESP_LOGW(TAG, "RX diagnostic: result=%d IRQ=0x%02x", (int)outcome.result,
                     event.irq);
        }
        if (elapsed % 10000u == 0u) {
            ESP_LOGI(TAG, "RX alive: accepted=%" PRIu32 " CRC=%" PRIu32
                     " malformed=%" PRIu32 " attempted_tx=%d",
                     rx.tracker.accepted, rx.crc_errors, rx.malformed,
                     tx_attempted ? 1 : 0);
        }
    }
    ESP_LOGI(TAG, "Final RX: accepted=%" PRIu32 " CRC=%" PRIu32
             " malformed=%" PRIu32 " unexpected_peer=%" PRIu32,
             rx.tracker.accepted, rx.crc_errors, rx.malformed, rx.unexpected_peer);
cleanup_uart:
    (void)uart_driver_delete(UART_NUM_0);
cleanup_radio:
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Manual test ended with %s", esp_err_to_name(ret));
    }
    ra02_radio_deinit();
    ESP_LOGI(TAG, "RF test ended; standby, SPI released");
}
#endif
