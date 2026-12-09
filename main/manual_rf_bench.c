#include "sdkconfig.h"
#if defined(CONFIG_LTV_BENCH_USB_SESSION)
#include "manual_rf_bench.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

#define BENCH_WINDOW_US 30000000ull
#define BENCH_MAX_TX 24u
#define BENCH_REPLY_GUARD_MS 20u

static const char *TAG = "ltv_bench";
static ltv_radio_status_t (*raw_tx)(ltv_radio_hal_t *, const uint8_t *, uint8_t, uint32_t);
static ltv_radio_status_t (*raw_rx)(ltv_radio_hal_t *, uint8_t *, size_t, ltv_rx_result_t *);
static ltv_radio_status_t (*raw_cad)(ltv_radio_hal_t *, bool *);
static bool armed, used, stopped;
static uint64_t deadline;
static unsigned tx_attempts, tx_ok, denied;

static void trace_frame(const char *direction, const uint8_t *wire, uint8_t len)
{
    static const char digits[] = "0123456789abcdef";
    char hex[2u * 24u + 1u];
    size_t n = len < 24u ? len : 24u;
    for (size_t k = 0; k < n; ++k) {
        hex[2u*k] = digits[wire[k] >> 4];
        hex[2u*k+1u] = digits[wire[k] & 15u];
    }
    hex[2u*n] = 0;
    ESP_LOGI(TAG, "BENCH_%s len=%u type=%u hex=%s%s", direction, len,
             ltv_wire_peek_type(wire, len), hex, n < len ? "..." : "");
    if (ltv_wire_peek_type(wire, len) == LTV_PKT_BEACON) {
        ltv_beacon_frame_t b;
        if (ltv_decode_beacon(wire, len, &b))
            ESP_LOGI(TAG, "BENCH_%s_BEACON src=%u role=%u count=%u digest=0x%08lx scheduled=%u",
                     direction, b.src_id, b.role, b.total_bundles,
                     (unsigned long)b.inventory_digest, b.scheduled_peer_id);
        else
            ESP_LOGW(TAG, "BENCH_%s_BEACON_INVALID", direction);
    }
}

static ltv_radio_status_t trace_rx(ltv_radio_hal_t *radio, uint8_t *buf, size_t cap,
                                    ltv_rx_result_t *result)
{
    ltv_radio_status_t st = raw_rx(radio, buf, cap, result);
    if (st != LTV_RADIO_OK)
        ESP_LOGW(TAG, "BENCH_RX_ERROR st=%d", (int)st);
    else if (result->packet_received) {
        trace_frame("RX", buf, result->length);
        ESP_LOGI(TAG, "BENCH_RX_METRICS rssi=%d snr=%d", result->rssi_dbm, result->snr_db);
    }
    return st;
}

static ltv_radio_status_t trace_cad(ltv_radio_hal_t *radio, bool *busy)
{
    ltv_radio_status_t st = raw_cad(radio, busy);
    ESP_LOGI(TAG, "BENCH_CAD st=%d busy=%u", (int)st,
             (st == LTV_RADIO_OK && *busy) ? 1u : 0u);
    return st;
}

static ltv_radio_status_t gated_tx(ltv_radio_hal_t *radio, const uint8_t *wire,
                                    uint8_t len, uint32_t timeout_ms)
{
    uint64_t now = (uint64_t)esp_timer_get_time();
    uint8_t type = ltv_wire_peek_type(wire, len);
    if (!armed || now >= deadline || tx_attempts >= BENCH_MAX_TX ||
        !raw_tx || !type || radio->active_mod.tx_power_dbm != 2) {
        denied++;
        return LTV_RADIO_ERR_UNSUPPORTED;
    }
    /* Allow the previous transmitter to finish TxDone polling and enter RX.
     * Applies only to this supervised bench profile. */
    if (type == LTV_PKT_HS_OFFER || type == LTV_PKT_HS_ACCEPT || type == LTV_PKT_SACK)
        vTaskDelay(pdMS_TO_TICKS(BENCH_REPLY_GUARD_MS));
    now = (uint64_t)esp_timer_get_time();
    if (now >= deadline || timeout_ms > (deadline - now)/1000u) {
        denied++;
        return LTV_RADIO_ERR_TIMEOUT;
    }
    tx_attempts++;
    ltv_radio_status_t st = raw_tx(radio, wire, len, timeout_ms);
    if (st == LTV_RADIO_OK) {
        tx_ok++;
        trace_frame("TX", wire, len);
    } else {
        ESP_LOGE(TAG, "BENCH_TX_ERROR type=%u len=%u st=%d", type, len, (int)st);
    }
    return st;
}

bool ltv_bench_install_tx_gate(ltv_radio_hal_t *radio)
{
    if (!radio || !radio->transmit || !radio->poll_rx || !radio->cad_check ||
        radio->transmit == gated_tx) return false;
    raw_tx = radio->transmit;
    raw_rx = radio->poll_rx;
    raw_cad = radio->cad_check;
    radio->transmit = gated_tx;
    radio->poll_rx = trace_rx;
    radio->cad_check = trace_cad;
    return true;
}

static size_t expected_payload(uint16_t origin, uint32_t seq, uint8_t *out)
{
    static const size_t sizes[] = {16u, 64u, 240u};
    if (origin < 1u || origin > 2u || seq < 1u || seq > 3u) return 0;
    size_t n = sizes[seq - 1u];
    for (size_t k = 0; k < n; ++k) out[k] = (uint8_t)(k ^ (origin * 31u) ^ (seq * 17u));
    out[0] = 'L'; out[1] = 'T'; out[2] = 'V'; out[3] = 0u;
    out[4] = (uint8_t)origin; out[5] = (uint8_t)seq;
    return n;
}

static bool check_records(ltv_dtn_node_t *node, const ltv_bundle_store_t *store)
{
    unsigned seen[2] = {0,0};
    bool valid = true;
    uint8_t bytes[LTV_DTN_MAX_DATA_PAYLOAD];
    for (size_t i = 0; i < LTV_STORE_MAX_ITEMS; ++i) {
        const ltv_store_item_t *it = &store->items[i];
        if (!it->valid) continue;
        size_t n = expected_payload(it->origin_id, it->bundle_seq, bytes);
        bool ok = n && !it->delivered_to_gateway && it->frag_idx == 0u &&
            it->frag_total == 1u && it->priority == LTV_PRIO_TELEMETRY_RECENT &&
            n == it->payload_len && memcmp(bytes, it->payload, n) == 0;
        if (ok) {
            unsigned bit = 1u << (it->bundle_seq - 1u);
            unsigned *mask = &seen[it->origin_id - 1u];
            if (*mask & bit) ok = false;
            *mask |= bit;
        }
        valid = valid && ok;
        ESP_LOGI(TAG, "BENCH_RECORD origin=%u seq=%lu len=%u exact=%u",
            it->origin_id, (unsigned long)it->bundle_seq, it->payload_len, ok);
    }
    ESP_LOGI(TAG, "BENCH_MASKS local=0x%x peer=0x%x", seen[node->cfg.node_id-1u],
             seen[2u-node->cfg.node_id]);
    return valid && seen[0] == 7u && seen[1] == 7u &&
        ltv_store_count_active(store, NULL) == 6u && !store->stats_gateway_purged;
}

static void status(const ltv_dtn_node_t *n)
{
    ESP_LOGI(TAG, "BENCH_STATUS node=%u armed=%u used=%u state=%u attempts=%u tx_ok=%u denied=%u beacon=%lu hs=%lu data_tx=%lu data_rx=%lu sack_tx=%lu sack_rx=%lu timeouts=%lu errors=%lu rssi=%d snr=%d unique=%lu dup=%lu purge=%lu",
        n->cfg.node_id, armed, used, (unsigned)n->state, tx_attempts, tx_ok, denied,
        (unsigned long)n->beacons_tx, (unsigned long)n->handshakes_completed,
        (unsigned long)n->data_packets_tx, (unsigned long)n->data_packets_rx,
        (unsigned long)n->sacks_tx, (unsigned long)n->sacks_rx,
        (unsigned long)n->session_timeouts, (unsigned long)n->radio_errors,
        n->last_rx_rssi_dbm, n->last_rx_snr_db,
        (unsigned long)n->store->stats_rx_unique, (unsigned long)n->store->stats_rx_duplicates,
        (unsigned long)n->store->stats_gateway_purged);
}

static void finish(ltv_dtn_node_t *n, const char *reason)
{
    armed = false; stopped = true;
    ltv_radio_status_t st = n->radio->standby(n->radio);
    bool exact = check_records(n, n->store);
    bool pass = exact && n->handshakes_completed && n->data_packets_tx >= 3u &&
        n->sacks_tx && n->sacks_rx && !n->session_timeouts && !n->radio_errors &&
        !denied && tx_attempts == tx_ok && st == LTV_RADIO_OK &&
        strcmp(reason, "session_end") == 0;
    status(n);
    ESP_LOGI(TAG, "BENCH_RESULT %s reason=%s standby=%d RF_LOCKED=1",
             pass ? "PASS" : "FAIL", reason, (int)st);
}

static void command(ltv_dtn_node_t *n, const char *cmd)
{
    if (strcmp(cmd, "STATUS") == 0) { status(n); return; }
    if (strcmp(cmd, "CADTEST") == 0) {
        /* Receive-only diagnostic: gate remains closed, no TX call. */
        if (armed || used || stopped) {
            ESP_LOGW(TAG, "CADTEST_REJECTED");
            return;
        }
        bool busy = false;
        ltv_radio_status_t rx = n->radio->start_rx_continuous(n->radio);
        ltv_radio_status_t cad = rx == LTV_RADIO_OK ?
            n->radio->cad_check(n->radio, &busy) : rx;
        ltv_radio_status_t standby = n->radio->standby(n->radio);
        ESP_LOGI(TAG, "CADTEST %s rx=%d cad=%d busy=%u standby=%d attempts=%u RF_LOCKED=1",
            (rx == LTV_RADIO_OK && cad == LTV_RADIO_OK && standby == LTV_RADIO_OK && !tx_attempts)
                ? "PASS" : "FAIL", (int)rx, (int)cad, busy, (int)standby, tx_attempts);
        return;
    }
    if (strcmp(cmd, "ABORT") == 0) {
        if (armed) finish(n, "abort");
        return;
    }
    bool start = strcmp(cmd, "START") == 0;
    bool arm = strcmp(cmd, "ARM") == 0;
    if ((!arm && !start) || used || stopped ||
        (arm && n->cfg.node_id != 1u) || (start && n->cfg.node_id != 2u)) {
        ESP_LOGW(TAG, "BENCH_COMMAND_REJECTED");
        return;
    }
    used = true;
    /* Clear stale RX and IRQ state before explicitly enabling session. */
    if (n->radio->standby(n->radio) != LTV_RADIO_OK ||
        n->radio->start_rx_continuous(n->radio) != LTV_RADIO_OK) {
        finish(n, "rx_start_failed"); return;
    }
    deadline = (uint64_t)esp_timer_get_time() + BENCH_WINDOW_US;
    armed = true;
    ESP_LOGI(TAG, "BENCH_%s node=%u window_ms=30000", start ? "STARTED" : "ARMED", n->cfg.node_id);
    if (start && !ltv_dtn_node_send_beacon(n, (uint64_t)esp_timer_get_time()))
        finish(n, "beacon_failed");
}

void ltv_bench_run(ltv_dtn_node_t *node, ltv_bundle_store_t *store)
{
    if (!node || !store || !raw_tx || node->radio->transmit != gated_tx ||
        !node->cfg.manual_beacons_only || node->cfg.adr_enabled ||
        node->cfg.node_id < 1u || node->cfg.node_id > 2u) return;
    uint8_t payload[LTV_DTN_MAX_DATA_PAYLOAD];
    for (uint32_t seq = 1u; seq <= 3u; ++seq) {
        size_t len = expected_payload(node->cfg.node_id, seq, payload);
        uint32_t actual = 0u;
        if (!ltv_store_enqueue_bundle(store, LTV_PRIO_TELEMETRY_RECENT,
                                       0u, payload, len, &actual) || actual != seq) {
            ESP_LOGE(TAG, "BENCH_SEED_FAILED"); return;
        }
    }
    usb_serial_jtag_driver_config_t usb = {.rx_buffer_size = 256, .tx_buffer_size = 2048};
    esp_err_t err = usb_serial_jtag_driver_install(&usb);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "BENCH_USB_FAILED %s", esp_err_to_name(err)); return;
    }
    usb_serial_jtag_vfs_use_driver();
    ESP_LOGI(TAG, "BENCH_READY node=%u seed=3 RF_LOCKED=1 TX_MAX=%u chip_dbm=2", node->cfg.node_id, BENCH_MAX_TX);
    char line[32]; size_t pos = 0; bool discard = false;
    for (;;) {
        uint8_t buf[32];
        int nr = usb_serial_jtag_read_bytes(buf, sizeof(buf), 0);
        for (int k = 0; k < nr; ++k) {
            uint8_t c = buf[k];
            if (c == '\n' || c == '\r') {
                if (pos && !discard) { line[pos] = 0; command(node, line); }
                pos = 0; discard = false;
            } else if (!discard) {
                if (pos >= sizeof(line)-1u || c < 32u || c > 126u) { pos=0; discard=true; }
                else line[pos++] = (char)c;
            }
        }
        if (armed) {
            uint64_t now = (uint64_t)esp_timer_get_time();
            if (now >= deadline || tx_attempts >= BENCH_MAX_TX) finish(node, "limit");
            else {
                ltv_dtn_node_tick(node, now);
                if (node->state == LTV_FSM_DISCOVERY_LISTEN && node->handshakes_completed)
                    finish(node, "session_end");
                else if (node->session_timeouts || node->radio_errors || denied)
                    finish(node, "radio_or_session_error");
            }
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}
#else
typedef int ltv_bench_disabled_translation_unit_t;
#endif
