/* Explicitly opted-in, one-session RA-02 bench application. */
#include "sdkconfig.h"
#if defined(CONFIG_LTV_MANUAL_RF_PING) && \
    (defined(CONFIG_LTV_MANUAL_PING_PONG_SESSION) || \
     defined(CONFIG_LTV_MANUAL_DATA_ACK_SESSION))

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/uart.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "link_packet.h"
#include "link_session.h"
#include "manual_session_tx.h"
#include "ra02_manual_tx.h"
#include "ra02_radio.h"
#include "ra02_rx_adapter.h"
#include "ra02_rx_frame.h"

#define SESSION_LISTEN_MS (180000u)
#define SESSION_POLL_MS (20u)
#define SESSION_ARM_TIMEOUT_US (180000000u)

#if defined(CONFIG_LTV_ROLE_NODE_B) && CONFIG_LTV_NODE_ID != 2
#error "The NODE_B manual link profile requires node ID 2"
#elif !defined(CONFIG_LTV_ROLE_NODE_B) && CONFIG_LTV_NODE_ID != 1
#error "The NODE_A manual link profile requires node ID 1"
#endif

static const char *TAG = "ltv_manual_link";

static uint64_t session_now_us(void)
{
    const int64_t now = esp_timer_get_time();
    return now < 0 ? 0u : (uint64_t)now;
}

static bool command_pending(ra02_manual_tx_input_t *input,
                            ra02_manual_command_t *command)
{
    uint8_t ch = 0u;
    while (uart_read_bytes(UART_NUM_0, &ch, 1u, 0u) == 1) {
        const ra02_manual_command_t parsed =
            ra02_manual_command_feed(input, (char)ch);
        if (parsed != RA02_MANUAL_COMMAND_NONE) {
            *command = parsed;
            return true;
        }
    }
    return false;
}

static const char *command_name(ra02_manual_command_t command)
{
    switch (command) {
    case RA02_MANUAL_COMMAND_ARM: return "ARM";
    case RA02_MANUAL_COMMAND_START: return "START";
    case RA02_MANUAL_COMMAND_ABORT: return "ABORT";
    case RA02_MANUAL_COMMAND_PING: return "PING";
    case RA02_MANUAL_COMMAND_ADD: return "ADD";
    case RA02_MANUAL_COMMAND_LIST: return "LIST";
    case RA02_MANUAL_COMMAND_SEND: return "SEND";
    case RA02_MANUAL_COMMAND_STATUS: return "STATUS";
    case RA02_MANUAL_COMMAND_DROP: return "DROP";
    default: return "INVALID";
    }
}

static const char *rx_result_name(ltv_link_session_rx_result_t result)
{
    switch (result) {
    case LTV_LINK_SESSION_RX_NONE: return "none";
    case LTV_LINK_SESSION_RX_PING_ACCEPTED: return "PING_ACCEPTED";
    case LTV_LINK_SESSION_RX_PONG_ACCEPTED: return "PONG_ACCEPTED";
    case LTV_LINK_SESSION_RX_DATA_ACCEPTED: return "DATA_ACCEPTED";
    case LTV_LINK_SESSION_RX_ACK_ACCEPTED: return "ACK_ACCEPTED";
    case LTV_LINK_SESSION_RX_DUPLICATE: return "duplicate";
    case LTV_LINK_SESSION_RX_REJECT_CRC: return "crc";
    case LTV_LINK_SESSION_RX_REJECT_LENGTH: return "length";
    case LTV_LINK_SESSION_RX_REJECT_FRAME: return "frame";
    case LTV_LINK_SESSION_RX_REJECT_VERSION: return "version";
    case LTV_LINK_SESSION_RX_REJECT_TYPE: return "type";
    case LTV_LINK_SESSION_RX_REJECT_PEER: return "peer";
    case LTV_LINK_SESSION_RX_REJECT_SEQUENCE: return "sequence";
    case LTV_LINK_SESSION_RX_REJECT_NONCE: return "nonce";
    case LTV_LINK_SESSION_RX_REJECT_DESTINATION: return "destination";
    case LTV_LINK_SESSION_RX_REJECT_MESSAGE_ID: return "message_id";
    case LTV_LINK_SESSION_RX_REJECT_STATE: return "state";
    case LTV_LINK_SESSION_RX_RADIO_ERROR: return "radio_error";
    case LTV_LINK_SESSION_RX_INVALID_EVENT: return "invalid_event";
    default: return "unknown";
    }
}

static void format_content_ascii(const ltv_link_data_payload_t *data,
                                char *out, size_t capacity)
{
    if (out == NULL || capacity == 0u) return;
    size_t n = 0u;
    if (data != NULL) {
        for (size_t i = 0u; i < data->content_len && n + 1u < capacity; ++i) {
            const uint8_t c = data->content[i];
            out[n++] = (c >= 0x20u && c <= 0x7eu && c != '"' && c != '\\') ?
                       (char)c : '.';
        }
    }
    out[n] = '\0';
}

static void log_session_summary(const ltv_link_session_t *session)
{
    ESP_LOGI(TAG, "Session end: state=%d tx_attempts=%" PRIu32
             " accepted_rx=%" PRIu32 " duplicate_rx=%" PRIu32
             " reject_crc=%" PRIu32 " reject_length=%" PRIu32
             " reject_frame=%" PRIu32 " reject_version=%" PRIu32
             " reject_type=%" PRIu32 " reject_peer=%" PRIu32
             " reject_sequence=%" PRIu32 " reject_nonce=%" PRIu32
             " reject_destination=%" PRIu32 " reject_message_id=%" PRIu32
             " reject_state=%" PRIu32,
             (int)session->state, session->tx_attempts, session->accepted_rx,
             session->duplicate_rx, session->rejected_crc,
             session->rejected_length, session->rejected_frame,
             session->rejected_version, session->rejected_type,
             session->rejected_peer, session->rejected_sequence,
             session->rejected_nonce, session->rejected_destination,
             session->rejected_message_id, session->rejected_state);
}

void ltv_manual_session_run(void)
{
#if defined(CONFIG_LTV_ROLE_NODE_B)
    const uint16_t expected_peer = 1u;
    const ltv_link_session_role_t session_role = LTV_LINK_SESSION_RESPONDER;
    const char *role = "NODE_B";
    const char *manual_command = "ARM";
#else
    const uint16_t expected_peer = 2u;
    const ltv_link_session_role_t session_role = LTV_LINK_SESSION_INITIATOR;
    const char *role = "NODE_A";
    const char *manual_command = "START";
#endif
    const uint16_t local_id = CONFIG_LTV_NODE_ID;
    esp_err_t ret = ESP_OK;
    bool radio_in_rx = false;
    bool uart_installed = false;

    ESP_LOGW(TAG, "EXPERIMENTAL MANUAL LINK SESSION: role=%s node_id=%u peer=%u",
             role, (unsigned)local_id, (unsigned)expected_peer);
#if defined(CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
    ESP_LOGW(TAG, "MODE=DATA/ACK; NO TX AT BOOT; one DATA and one ACK maximum, no retries");
#else
    ESP_LOGW(TAG, "NO TX AT BOOT; one PING/PONG maximum, no automatic retries");
#endif
    ESP_LOGW(TAG, "Type %s + Enter on UART0; ABORT ends the session", manual_command);
    ESP_LOGW(TAG, "Nonce is a session correlator, not authentication");
    ESP_LOGW(TAG, "PA_BOOST nominal +2 dBm conducted; not measured EIRP");
    if ((local_id != 1u && local_id != 2u) || local_id == expected_peer) {
        ESP_LOGE(TAG, "Wrong node identity/role; refusing experimental session");
        return;
    }

    uint8_t version = 0u, mode = 0u;
    uint32_t frequency = 0u;
    ret = ra02_radio_probe(&version);
    if (ret != ESP_OK) goto cleanup;
    ret = ra02_radio_enter_lora_standby(&mode);
    if (ret != ESP_OK) goto cleanup;
    ret = ra02_radio_prepare_receive(&frequency);
    if (ret != ESP_OK) goto cleanup;
    if (version != 0x12u || mode != 0x89u || frequency != 433920000u) {
        ret = ESP_ERR_INVALID_RESPONSE;
        ESP_LOGE(TAG, "Unexpected radio identity/profile; no RF attempt");
        goto cleanup;
    }
    ESP_LOGI(TAG, "Radio ready: RegVersion=0x%02x standby=0x%02x freq=%" PRIu32,
             version, mode, frequency);
    ret = ra02_radio_start_receive();
    if (ret != ESP_OK) goto cleanup;
    radio_in_rx = true;
    ESP_LOGI(TAG, "RX continuous ready; waiting for explicit %s command/session",
             manual_command);

    ret = uart_driver_install(UART_NUM_0, 256, 0, 0, NULL, 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "UART0 manual control unavailable: %s; no TX",
                 esp_err_to_name(ret));
        goto cleanup;
    }
    uart_installed = true;
    (void)uart_flush_input(UART_NUM_0);

    ltv_link_session_t session = {0};
#if defined(CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
    const bool session_initialized = ltv_link_session_init_data_ack(
        &session, session_role, local_id, expected_peer);
#else
    const bool session_initialized = ltv_link_session_init(
        &session, session_role, local_id, expected_peer);
#endif
    if (!session_initialized) {
        ret = ESP_ERR_INVALID_ARG;
        goto cleanup;
    }
    ra02_manual_tx_input_t serial = {0};
    const uint64_t listen_start = session_now_us();
    for (uint32_t tick = 0u;; ++tick) {
        vTaskDelay(pdMS_TO_TICKS(SESSION_POLL_MS));

        ra02_manual_command_t command = RA02_MANUAL_COMMAND_NONE;
        if (command_pending(&serial, &command)) {
            ESP_LOGI(TAG, "UART command received: %s", command_name(command));
            if (command == RA02_MANUAL_COMMAND_ABORT) {
                (void)ltv_link_session_abort(&session);
                ESP_LOGW(TAG, "Session aborted by operator; no further RF attempts");
                break;
            }
            if (session_role == LTV_LINK_SESSION_RESPONDER &&
                command == RA02_MANUAL_COMMAND_ARM) {
                if (ltv_link_session_arm(&session, session_now_us(),
                                         SESSION_ARM_TIMEOUT_US)) {
#if defined(CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
                    ESP_LOGW(TAG, "RESPONDER ARMED for one valid DATA; authorization expires in 180 s");
#else
                    ESP_LOGW(TAG, "RESPONDER ARMED for one valid PING; authorization expires in 180 s");
#endif
                } else {
                    ESP_LOGW(TAG, "ARM rejected in session state=%d",
                             (int)session.state);
                }
            } else if (session_role == LTV_LINK_SESSION_INITIATOR &&
                       command == RA02_MANUAL_COMMAND_START) {
                ltv_link_packet_t request = {0};
#if defined(CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
                static const uint8_t content[] = "LTV2B2M:HELLO";
                if (!ltv_link_session_start_data_ack(
                        &session, expected_peer, 1u, content,
                        sizeof(content) - 1u, &request)) {
                    ESP_LOGE(TAG, "START rejected in state=%d; no TX",
                             (int)session.state);
                    continue;
                }
                ESP_LOGW(TAG, "SESSION START: one DATA message_id=(%u,%" PRIu32
                         ") destination=%u content=\"%s\"",
                         (unsigned)request.sender_id, request.sequence,
                         (unsigned)expected_peer, content);
#else
                uint32_t nonce = esp_random();
                if (nonce == 0u) nonce = 1u;
                if (!ltv_link_session_start(&session, nonce, &request)) {
                    ESP_LOGE(TAG, "START rejected in state=%d; no TX",
                             (int)session.state);
                    continue;
                }
                ESP_LOGW(TAG, "SESSION START: one PING seq=%" PRIu32
                         " nonce=%08" PRIx32,
                         request.sequence, nonce);
#endif
                const ltv_manual_tx_result_t sent =
                    ltv_manual_send_one_packet(&request, radio_in_rx);
                radio_in_rx = sent.rx_active;
                if (sent.result == ESP_OK && sent.physical_tx_done) {
                    if (!ltv_link_session_tx_done(&session, session_now_us())) {
                        (void)ltv_link_session_tx_failed(&session, false);
                        ret = ESP_ERR_INVALID_STATE;
                        break;
                    }
#if defined(CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
                    ESP_LOGI(TAG, "DATA TxDone; waiting up to 2000 ms for matching ACK");
#else
                    ESP_LOGI(TAG, "PING TxDone; waiting up to 2000 ms for matching PONG");
#endif
                } else {
                    (void)ltv_link_session_tx_failed(
                        &session, sent.result == ESP_ERR_TIMEOUT);
                    ret = sent.result;
                    break;
                }
            } else if (command == RA02_MANUAL_COMMAND_PING) {
                ESP_LOGW(TAG, "Legacy PING command is not a session trigger; use %s",
                         manual_command);
            } else if (command == RA02_MANUAL_COMMAND_ARM ||
                       command == RA02_MANUAL_COMMAND_START) {
                ESP_LOGW(TAG, "%s is not valid for role %s", command_name(command), role);
            } else if (command == RA02_MANUAL_COMMAND_ADD ||
                       command == RA02_MANUAL_COMMAND_LIST ||
                       command == RA02_MANUAL_COMMAND_SEND ||
                       command == RA02_MANUAL_COMMAND_STATUS ||
                       command == RA02_MANUAL_COMMAND_DROP) {
                ESP_LOGW(TAG, "%s requires the separate 2B.2N queue profile",
                         command_name(command));
            }
        }

        uint8_t frame_buffer[RA02_RX_FRAME_MAX] = {0};
        ra02_radio_rx_event_t radio_event = {0};
        ret = ra02_radio_poll_frame(frame_buffer, sizeof(frame_buffer),
                                    &radio_event);
        if (ret != ESP_OK) {
            ltv_radio_event_t error = {.kind = LTV_EVENT_ERROR};
            (void)ltv_link_session_receive(&session, &error, session_now_us());
            ESP_LOGE(TAG, "RA-02 RX poll failed: %s", esp_err_to_name(ret));
            break;
        }
        ltv_radio_event_t event = {0};
        if (!ra02_rx_translate(radio_event.kind, frame_buffer,
                               radio_event.length, radio_event.rssi_q4,
                               radio_event.snr_q4, &event)) {
            event.kind = LTV_EVENT_ERROR;
        }
        const ltv_link_session_rx_result_t rx_result =
            ltv_link_session_receive(&session, &event, session_now_us());
#if defined(CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
        if (rx_result == LTV_LINK_SESSION_RX_DATA_ACCEPTED ||
            rx_result == LTV_LINK_SESSION_RX_ACK_ACCEPTED) {
            ltv_link_packet_t decoded = {0};
            (void)ltv_link_packet_decode(event.bytes, event.length, &decoded);
            if (decoded.type == LTV_LINK_TYPE_DATA) {
                ltv_link_data_payload_t data = {0};
                char content_ascii[LTV_LINK_DATA_CONTENT_MAX + 1u] = {0};
                if (ltv_link_data_payload_decode(decoded.payload,
                                                 decoded.payload_len, &data)) {
                    format_content_ascii(&data, content_ascii,
                                         sizeof(content_ascii));
                    ESP_LOGI(TAG, "PHYSICAL RxDone: DATA VALID peer=%u"
                             " message_id=(%u,%" PRIu32 ") destination=%u"
                             " content_len=%u content=\"%s\" bytes=%u crc=OK"
                             " RSSI_q4=%d SNR_q4=%d",
                             (unsigned)decoded.sender_id,
                             (unsigned)decoded.sender_id, decoded.sequence,
                             (unsigned)data.destination_id,
                             (unsigned)data.content_len, content_ascii,
                             (unsigned)event.length, (int)event.rssi_q4,
                             (int)event.snr_q4);
                }
            } else {
                uint16_t data_origin = 0u;
                (void)ltv_link_ack_payload_decode(decoded.payload,
                                                  decoded.payload_len,
                                                  &data_origin);
                ESP_LOGI(TAG, "PHYSICAL RxDone: ACK VALID peer=%u"
                         " for_message_id=(%u,%" PRIu32 ") bytes=%u crc=OK"
                         " RSSI_q4=%d SNR_q4=%d",
                         (unsigned)decoded.sender_id, (unsigned)data_origin,
                         decoded.sequence, (unsigned)event.length,
                         (int)event.rssi_q4, (int)event.snr_q4);
            }
        } else if (rx_result != LTV_LINK_SESSION_RX_NONE) {
            ESP_LOGW(TAG, "RX session result=%s IRQ=0x%02x",
                     rx_result_name(rx_result), radio_event.irq);
        }
#else
        if (rx_result == LTV_LINK_SESSION_RX_PING_ACCEPTED ||
            rx_result == LTV_LINK_SESSION_RX_PONG_ACCEPTED) {
            ltv_link_packet_t decoded = {0};
            (void)ltv_link_packet_decode(event.bytes, event.length, &decoded);
            uint32_t nonce = 0u;
            (void)ltv_link_session_payload_decode(decoded.type, decoded.payload,
                                                   decoded.payload_len, &nonce);
            ESP_LOGI(TAG, "PHYSICAL RxDone: %s VALID peer=%u seq=%" PRIu32
                     " bytes=%u crc=OK nonce=%08" PRIx32
                     " RSSI_q4=%d SNR_q4=%d",
                     decoded.type == LTV_LINK_TYPE_PING ? "PING" : "PONG",
                     (unsigned)decoded.sender_id, decoded.sequence,
                     (unsigned)event.length, nonce, (int)event.rssi_q4,
                     (int)event.snr_q4);
        } else if (rx_result != LTV_LINK_SESSION_RX_NONE) {
            ESP_LOGW(TAG, "RX session result=%s IRQ=0x%02x",
                     rx_result_name(rx_result), radio_event.irq);
        }
#endif
        if (session.state == LTV_LINK_SESSION_ERROR) {
            ret = ESP_ERR_INVALID_RESPONSE;
            break;
        }

        ltv_link_packet_t reply = {0};
        const ltv_link_session_action_t action =
            ltv_link_session_poll(&session, session_now_us(), &reply);
        if (action == LTV_LINK_SESSION_ACTION_SEND_PONG ||
            action == LTV_LINK_SESSION_ACTION_SEND_ACK) {
#if defined(CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
            ESP_LOGW(TAG, "Valid DATA accepted; consuming ARM for one ACK attempt");
#else
            ESP_LOGW(TAG, "Valid PING accepted; consuming ARM for one PONG attempt");
#endif
            const ltv_manual_tx_result_t sent =
                ltv_manual_send_one_packet(&reply, radio_in_rx);
            radio_in_rx = sent.rx_active;
            if (sent.result == ESP_OK && sent.physical_tx_done) {
                if (!ltv_link_session_tx_done(&session, session_now_us())) {
                    (void)ltv_link_session_tx_failed(&session, false);
                    ret = ESP_ERR_INVALID_STATE;
                    break;
                }
#if defined(CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
                ESP_LOGI(TAG, "ACK TxDone; responder session complete");
#else
                ESP_LOGI(TAG, "PONG TxDone; responder session complete");
#endif
            } else {
                (void)ltv_link_session_tx_failed(
                    &session, sent.result == ESP_ERR_TIMEOUT);
                ret = sent.result;
                break;
            }
        }

        if (ltv_link_session_is_terminal(&session)) break;
        const uint64_t now_us = session_now_us();
        const uint64_t elapsed_us = now_us >= listen_start ? now_us - listen_start : 0u;
        if (((tick + 1u) % (10000u / SESSION_POLL_MS)) == 0u) {
            ESP_LOGI(TAG, "Session waiting: elapsed=%" PRIu64 " s state=%d",
                     elapsed_us / 1000000u, (int)session.state);
        }
        /* The boot listen window bounds only the period before manual START.
         * Once armed, ARM's own deadline applies; the bounded response deadline
         * must be allowed to run even if START was near the window's end. */
        if (session.state == LTV_LINK_SESSION_IDLE &&
            elapsed_us >= (uint64_t)SESSION_LISTEN_MS * 1000u) break;
    }

    if (session.state == LTV_LINK_SESSION_IDLE) {
        ESP_LOGW(TAG, "No session command accepted in 180 s; no RF attempt");
    } else if (session.state == LTV_LINK_SESSION_TIMEOUT &&
               session.role == LTV_LINK_SESSION_INITIATOR &&
               session.tx_attempts == 1u && ret == ESP_OK) {
#if defined(CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
        ESP_LOGW(TAG, "ACK timeout; session closed without retry");
 #else
        ESP_LOGW(TAG, "PONG timeout; session closed without retry");
 #endif
    } else if (session.state == LTV_LINK_SESSION_TIMEOUT &&
               session.role == LTV_LINK_SESSION_RESPONDER &&
               session.tx_attempts == 0u) {
#if defined(CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
        ESP_LOGW(TAG, "ARM authorization expired before DATA; no RF attempt");
 #else
        ESP_LOGW(TAG, "ARM authorization expired before PING; no RF attempt");
 #endif
    } else if (session.state == LTV_LINK_SESSION_ARMED) {
        (void)ltv_link_session_poll(&session, session_now_us(), NULL);
        if (session.state == LTV_LINK_SESSION_ARMED) {
            (void)ltv_link_session_abort(&session);
#if defined(CONFIG_LTV_MANUAL_DATA_ACK_SESSION)
            ESP_LOGW(TAG, "Listen window ended before DATA; authorization revoked");
#else
            ESP_LOGW(TAG, "Listen window ended before PING; authorization revoked");
#endif
        }
    } else if (session.state == LTV_LINK_SESSION_WAIT_PONG ||
               session.state == LTV_LINK_SESSION_WAIT_ACK) {
        (void)ltv_link_session_poll(&session, session_now_us(), NULL);
        if (session.state == LTV_LINK_SESSION_WAIT_PONG ||
            session.state == LTV_LINK_SESSION_WAIT_ACK) {
            (void)ltv_link_session_abort(&session);
            ESP_LOGW(TAG, "Session window ended; waiting stopped without retry");
        }
    }
    log_session_summary(&session);

cleanup:
    if (uart_installed) (void)uart_driver_delete(UART_NUM_0);
    if (radio_in_rx) {
        const esp_err_t stop_result = ra02_radio_stop_receive();
        if (stop_result == ESP_OK) {
            ESP_LOGI(TAG, "Session radio returned to LoRa standby");
        } else {
            ESP_LOGE(TAG, "Session RX stop failed: %s", esp_err_to_name(stop_result));
            if (ret == ESP_OK) ret = stop_result;
        }
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Manual link session ended with %s", esp_err_to_name(ret));
    }
    ra02_radio_deinit();
    ESP_LOGI(TAG, "Session app ended; no automatic follow-up session");
}

#endif
