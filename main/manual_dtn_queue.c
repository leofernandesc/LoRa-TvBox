/* Manual, NVS-backed outbound queue and durable receiver inbox for the RA-02 bench. */
#include "sdkconfig.h"
#if defined(CONFIG_LTV_MANUAL_RF_PING) && \
    defined(CONFIG_LTV_MANUAL_DTN_QUEUE_SESSION)

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/uart.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "dtn_queue_nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "dtn_queue.h"
#include "dtn_queue_persistence.h"
#include "link_packet.h"
#include "link_session.h"
#include "manual_session_tx.h"
#include "ra02_manual_tx.h"
#include "ra02_radio.h"
#include "ra02_rx_adapter.h"
#include "ra02_rx_frame.h"

#define QUEUE_POLL_MS (20u)
#define QUEUE_ARM_TIMEOUT_US (180000000u)
#define QUEUE_LOG_INTERVAL_US (10000000u)
#define QUEUE_DEFAULT_CAPACITY ((size_t)CONFIG_LTV_MANUAL_DTN_QUEUE_CAPACITY)

#if defined(CONFIG_LTV_ROLE_NODE_B) && CONFIG_LTV_NODE_ID != 2
#error "The NODE_B manual queue profile requires node ID 2"
#elif !defined(CONFIG_LTV_ROLE_NODE_B) && CONFIG_LTV_NODE_ID != 1
#error "The NODE_A manual queue profile requires node ID 1"
#endif

static const char *TAG = "ltv_dtn_queue";
static const uint8_t SAMPLE_CONTENT[] = "LTV2B2N:QUEUED";

static uint64_t now_us(void)
{
    const int64_t value = esp_timer_get_time();
    return value < 0 ? 0u : (uint64_t)value;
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
    case RA02_MANUAL_COMMAND_PING: return "PING";
    case RA02_MANUAL_COMMAND_ARM: return "ARM";
    case RA02_MANUAL_COMMAND_START: return "START";
    case RA02_MANUAL_COMMAND_ABORT: return "ABORT";
    case RA02_MANUAL_COMMAND_ADD: return "ADD";
    case RA02_MANUAL_COMMAND_LIST: return "LIST";
    case RA02_MANUAL_COMMAND_SEND: return "SEND";
    case RA02_MANUAL_COMMAND_STATUS: return "STATUS";
    case RA02_MANUAL_COMMAND_DROP: return "DROP";
    case RA02_MANUAL_COMMAND_INBOX: return "INBOX";
    default: return "INVALID";
    }
}

static void log_message(const ltv_dtn_message_t *message)
{
    ESP_LOGI(TAG, "Message id=(%u,%" PRIu32 ") destination=%u state=%s content_len=%u",
             (unsigned)message->id.origin_id, message->id.sequence,
             (unsigned)message->destination_id,
             ltv_dtn_message_state_name(message->state),
             (unsigned)message->content_len);
}

static void log_queue(const ltv_dtn_queue_t *queue)
{
    const size_t count = ltv_dtn_queue_count(queue);
    ESP_LOGI(TAG, "Queue: count=%u capacity=%u storage=NVS-backed",
             (unsigned)count, (unsigned)ltv_dtn_queue_capacity(queue));
    for (size_t i = 0u; i < count; ++i) {
        ltv_dtn_message_t message = {0};
        if (ltv_dtn_queue_get_at(queue, i, &message) != LTV_DTN_QUEUE_OK) {
            ESP_LOGE(TAG, "Queue read failed at index=%u", (unsigned)i);
            return;
        }
        log_message(&message);
    }
}

static void print_status(const ltv_dtn_queue_t *queue, uint16_t local_id,
                         uint32_t sequence)
{
    const ltv_dtn_message_id_t id = {
        .origin_id = local_id,
        .sequence = sequence
    };
    ltv_dtn_message_t message = {0};
    const ltv_dtn_queue_result_t result =
        ltv_dtn_queue_get(queue, id, &message);
    if (result != LTV_DTN_QUEUE_OK) {
        ESP_LOGW(TAG, "STATUS id=(%u,%" PRIu32 ") unavailable: result=%d",
                 (unsigned)local_id, sequence, (int)result);
        return;
    }
    log_message(&message);
    if (message.state == LTV_DTN_MESSAGE_ACKED_VOLATILE) {
        ESP_LOGW(TAG, "ACK means peer validated DATA in RAM only; no durable-storage guarantee");
    } else if (message.state == LTV_DTN_MESSAGE_ACKED_DURABLE) {
        ESP_LOGI(TAG, "Peer confirmed durable inbox commit; local copy remains until explicit DROP");
    }
}

static bool init_idle_session(ltv_link_session_t *session, uint16_t local_id,
                              uint16_t peer_id)
{
    const ltv_link_session_role_t role =
        local_id == 2u ? LTV_LINK_SESSION_RESPONDER :
                         LTV_LINK_SESSION_INITIATOR;
    return ltv_link_session_init_data_durable_ack(session, role, local_id,
                                                   peer_id);
}

static ltv_dtn_persist_result_t mark_active_message_failed(
    ltv_dtn_queue_persistence_t *persistence, ltv_dtn_queue_t *queue,
    bool *has_active_message, ltv_dtn_message_id_t active_id)
{
    if (!*has_active_message) return LTV_DTN_PERSIST_OK;
    const ltv_dtn_persist_result_t result =
        ltv_dtn_queue_persistence_mark_failed(persistence, queue, active_id);
    if (result == LTV_DTN_PERSIST_OK) {
        ESP_LOGW(TAG, "Message id=(%u,%" PRIu32 ") state=FAILED; retained, no retry",
                 (unsigned)active_id.origin_id, active_id.sequence);
    } else {
        ESP_LOGE(TAG, "Could not persist FAILED state for id=(%u,%" PRIu32 "): %s",
                 (unsigned)active_id.origin_id, active_id.sequence,
                 ltv_dtn_persist_result_name(result));
    }
    *has_active_message = false;
    return result;
}

static bool reset_session(ltv_link_session_t *session, bool *session_active,
                          uint16_t local_id, uint16_t peer_id)
{
    if (!init_idle_session(session, local_id, peer_id)) return false;
    *session_active = false;
    return true;
}

static bool decode_received_data(const ltv_radio_event_t *event,
                                 ltv_link_packet_t *packet,
                                 ltv_link_data_payload_t *data)
{
    if (event == NULL || packet == NULL || data == NULL ||
        ltv_link_packet_decode(event->bytes, event->length, packet) !=
            LTV_LINK_DECODE_OK ||
        packet->type != LTV_LINK_TYPE_DATA ||
        !ltv_link_data_payload_decode(packet->payload, packet->payload_len,
                                      data)) {
        return false;
    }
    return true;
}

static void log_received_data(const ltv_radio_event_t *event,
                              const ltv_link_packet_t *packet,
                              const ltv_link_data_payload_t *data)
{
    char content[LTV_LINK_DATA_CONTENT_MAX + 1u] = {0};
    size_t out = 0u;
    for (size_t i = 0u; i < data->content_len; ++i) {
        const uint8_t ch = data->content[i];
        content[out++] = (ch >= 0x20u && ch <= 0x7eu &&
                          ch != '"' && ch != '\\') ? (char)ch : '.';
    }
    content[out] = '\0';
    ESP_LOGI(TAG, "PHYSICAL RxDone: DATA VALID peer=%u message_id=(%u,%" PRIu32
             ") content_len=%u content=\"%s\" crc=OK RSSI_q4=%d SNR_q4=%d",
             (unsigned)packet->sender_id, (unsigned)packet->sender_id,
             packet->sequence, (unsigned)data->content_len, content,
             (int)event->rssi_q4, (int)event->snr_q4);
}

static void log_inbox(const ltv_dtn_queue_t *inbox)
{
    ESP_LOGI(TAG, "Persistent inbox: count=%u capacity=%u; ACK means committed locally on NODE_B only",
             (unsigned)ltv_dtn_queue_count(inbox),
             (unsigned)ltv_dtn_queue_capacity(inbox));
    for (size_t i = 0u; i < inbox->count; ++i) {
        ltv_dtn_message_t message = {0};
        if (ltv_dtn_queue_get_at(inbox, i, &message) != LTV_DTN_QUEUE_OK) {
            ESP_LOGE(TAG, "Inbox read failed at index=%u", (unsigned)i);
            return;
        }
        char content[LTV_LINK_DATA_CONTENT_MAX + 1u] = {0};
        for (size_t j = 0u; j < message.content_len; ++j) {
            const uint8_t ch = message.content[j];
            content[j] = (ch >= 0x20u && ch <= 0x7eu &&
                          ch != '"' && ch != '\\') ? (char)ch : '.';
        }
        ESP_LOGI(TAG, "Inbox id=(%u,%" PRIu32 ") origin=%u destination=%u state=%s content_len=%u content=\"%s\"",
                 (unsigned)message.id.origin_id, message.id.sequence,
                 (unsigned)message.id.origin_id,
                 (unsigned)message.destination_id,
                 ltv_dtn_message_state_name(message.state),
                 (unsigned)message.content_len, content);
    }
}

void ltv_manual_dtn_queue_run(void)
{
    const uint16_t local_id = (uint16_t)CONFIG_LTV_NODE_ID;
    const uint16_t peer_id = local_id == 1u ? 2u : 1u;
    const size_t capacity = QUEUE_DEFAULT_CAPACITY;
    esp_err_t ret = ESP_OK;
    bool radio_in_rx = false;
    bool uart_installed = false;
    bool nvs_opened = false;
    bool inbox_nvs_opened = false;
    bool queue_ready = false;
    bool inbox_ready = false;
    ltv_dtn_queue_t queue = {0};
    ltv_dtn_queue_nvs_t nvs_backend = {0};
    ltv_dtn_queue_storage_t storage = {0};
    ltv_dtn_queue_persistence_t persistence = {0};
    ltv_dtn_queue_t inbox = {0};
    ltv_dtn_queue_nvs_t inbox_nvs_backend = {0};
    ltv_dtn_queue_storage_t inbox_storage = {0};
    ltv_dtn_queue_persistence_t inbox_persistence = {0};
    ltv_link_session_t session = {0};
    bool session_active = false;
    bool has_active_message = false;
    ltv_dtn_message_id_t active_message_id = {0};

    ESP_LOGW(TAG, "EXPERIMENTAL 2B.2P: role=%s node_id=%u peer=%u queue_capacity=%u",
#if defined(CONFIG_LTV_ROLE_NODE_B)
             "NODE_B",
#else
             "NODE_A",
#endif
             (unsigned)local_id, (unsigned)peer_id, (unsigned)capacity);
    ESP_LOGW(TAG, "TX is manual only: no transmission at boot, no auto-forward, no retry");
    ESP_LOGW(TAG, "Sender ACKED_DURABLE means the peer committed its inbox; local copy remains until explicit DROP");
    ESP_LOGI(TAG, "UART0: ADD | LIST | STATUS <seq> | SEND <seq> | DROP <seq> | ARM | ABORT | INBOX (NODE_B)");
    ESP_LOGI(TAG, "ADD inserts fixed sample \"LTV2B2N:QUEUED\"; successful mutations are committed before success");

    if (local_id != 1u && local_id != 2u) {
        ESP_LOGE(TAG, "Unexpected node identity; refusing queue session");
        return;
    }
    ret = ltv_dtn_queue_nvs_open(&nvs_backend, &storage);
    if (ret != ESP_OK) goto cleanup;
    nvs_opened = true;
    bool queue_loaded = false;
    size_t interrupted_attempts = 0u;
    const ltv_dtn_persist_result_t opened = ltv_dtn_queue_persistence_open(
        &persistence, &queue, local_id, capacity, &storage, &queue_loaded,
        &interrupted_attempts);
    if (opened != LTV_DTN_PERSIST_OK) {
        ESP_LOGE(TAG, "Queue recovery failed: %s; persistent bytes were not erased and RF service is disabled",
                 ltv_dtn_persist_result_name(opened));
        ret = opened == LTV_DTN_PERSIST_STORAGE_ERROR ? ESP_FAIL :
                                                        ESP_ERR_INVALID_RESPONSE;
        goto cleanup;
    }
    queue_ready = true;
    if (queue_loaded) {
        ESP_LOGI(TAG, "NVS queue restored: count=%u next_sequence=%" PRIu32,
                 (unsigned)queue.count, queue.next_sequence);
    } else {
        ESP_LOGI(TAG, "NVS queue snapshot absent; initialized empty queue (no existing data overwritten)");
    }
    if (interrupted_attempts > 0u) {
        ESP_LOGW(TAG, "Recovered %u interrupted IN_FLIGHT message(s) as FAILED; no automatic TX",
                 (unsigned)interrupted_attempts);
    }

    if (local_id == 2u) {
        ret = ltv_dtn_queue_nvs_open_named(&inbox_nvs_backend,
                                            &inbox_storage,
                                            "ltv_inbox", "snapshot");
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Persistent inbox NVS open failed: %s; durable ACK path disabled; no data erased",
                     esp_err_to_name(ret));
            goto cleanup;
        }
        inbox_nvs_opened = true;
        bool inbox_loaded = false;
        size_t inbox_interrupted = 0u;
        const ltv_dtn_persist_result_t inbox_opened =
            ltv_dtn_queue_persistence_open(
                &inbox_persistence, &inbox, local_id, capacity,
                &inbox_storage, &inbox_loaded, &inbox_interrupted);
        if (inbox_opened != LTV_DTN_PERSIST_OK) {
            ESP_LOGE(TAG, "Persistent inbox recovery failed: %s; no durable ACK or RF service; stored bytes were preserved",
                     ltv_dtn_persist_result_name(inbox_opened));
            ret = ESP_ERR_INVALID_RESPONSE;
            goto cleanup;
        }
        inbox_ready = true;
        ESP_LOGI(TAG, "NVS inbox %s: count=%u",
                 inbox_loaded ? "restored" : "absent, initialized empty",
                 (unsigned)inbox.count);
        if (inbox_interrupted > 0u) {
            ESP_LOGW(TAG, "Inbox contains %u interrupted outgoing attempt(s) recovered as FAILED",
                     (unsigned)inbox_interrupted);
        }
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
    ESP_LOGI(TAG, "RX continuous ready; waiting for manual queue/session commands");

    ret = uart_driver_install(UART_NUM_0, 256, 0, 0, NULL, 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "UART0 manual control unavailable: %s; no TX",
                 esp_err_to_name(ret));
        goto cleanup;
    }
    uart_installed = true;
    (void)uart_flush_input(UART_NUM_0);
    if (!init_idle_session(&session, local_id, peer_id)) {
        ret = ESP_ERR_INVALID_ARG;
        goto cleanup;
    }

    ra02_manual_tx_input_t serial = {0};
    uint64_t last_log_us = now_us();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(QUEUE_POLL_MS));
        ra02_manual_command_t command = RA02_MANUAL_COMMAND_NONE;
        if (command_pending(&serial, &command)) {
            ESP_LOGI(TAG, "UART command received: %s", command_name(command));
            if (command == RA02_MANUAL_COMMAND_ADD) {
                ltv_dtn_message_id_t id = {0};
                const ltv_dtn_persist_result_t add =
                    ltv_dtn_queue_persistence_enqueue(
                        &persistence, &queue, peer_id, SAMPLE_CONTENT,
                        sizeof(SAMPLE_CONTENT) - 1u, &id);
                if (add == LTV_DTN_PERSIST_OK) {
                    ESP_LOGI(TAG, "Message queued id=(%u,%" PRIu32
                             ") destination=%u state=PENDING content_len=%u persisted=NVS",
                             (unsigned)id.origin_id, id.sequence,
                             (unsigned)peer_id,
                             (unsigned)(sizeof(SAMPLE_CONTENT) - 1u));
                } else {
                    ESP_LOGW(TAG, "ADD not committed: result=%s count=%u capacity=%u",
                             ltv_dtn_persist_result_name(add),
                             (unsigned)ltv_dtn_queue_count(&queue),
                             (unsigned)ltv_dtn_queue_capacity(&queue));
                }
            } else if (command == RA02_MANUAL_COMMAND_LIST) {
                log_queue(&queue);
            } else if (command == RA02_MANUAL_COMMAND_STATUS) {
                print_status(&queue, local_id, serial.argument);
            } else if (command == RA02_MANUAL_COMMAND_DROP) {
                const ltv_dtn_persist_result_t drop =
                    ltv_dtn_queue_persistence_remove(
                    &persistence, &queue, (ltv_dtn_message_id_t){
                        .origin_id = local_id,
                        .sequence = serial.argument
                    });
                if (drop == LTV_DTN_PERSIST_OK) {
                    ESP_LOGW(TAG, "Message removed explicitly and NVS snapshot committed id=(%u,%" PRIu32 ")",
                             (unsigned)local_id, serial.argument);
                } else {
                    ESP_LOGW(TAG, "DROP not committed for seq=%" PRIu32 " result=%s",
                             serial.argument, ltv_dtn_persist_result_name(drop));
                }
            } else if (command == RA02_MANUAL_COMMAND_INBOX) {
                if (local_id != 2u || !inbox_ready) {
                    ESP_LOGW(TAG, "INBOX is available only on NODE_B after successful NVS recovery");
                } else {
                    log_inbox(&inbox);
                }
            } else if (command == RA02_MANUAL_COMMAND_ABORT) {
                if (session_active && ltv_link_session_abort(&session)) {
                    if (mark_active_message_failed(
                            &persistence, &queue, &has_active_message,
                            active_message_id) != LTV_DTN_PERSIST_OK) {
                        ret = ESP_FAIL;
                        break;
                    }
                    ESP_LOGW(TAG, "Session aborted; no further RF attempt in this session");
                    if (!reset_session(&session, &session_active, local_id, peer_id)) {
                        ret = ESP_ERR_INVALID_STATE;
                        break;
                    }
                } else {
                    ESP_LOGW(TAG, "ABORT ignored: no active session");
                }
            } else if (command == RA02_MANUAL_COMMAND_ARM) {
                if (local_id != 2u) {
                    ESP_LOGW(TAG, "ARM is reserved for NODE_B in this bench profile");
                } else if (!inbox_ready || !inbox_persistence.ready) {
                    ESP_LOGE(TAG, "ARM rejected: persistent inbox is unavailable; durable ACK cannot be produced");
                } else if (session_active) {
                    ESP_LOGW(TAG, "ARM rejected: a session is already active");
                } else if (ltv_link_session_arm(&session, now_us(),
                                               QUEUE_ARM_TIMEOUT_US)) {
                    session_active = true;
                    ESP_LOGW(TAG, "Responder armed for one DATA; expires in 180 s; ACK_DURABLE requires NVS commit");
                } else {
                    ESP_LOGW(TAG, "ARM rejected in session state=%d", (int)session.state);
                }
            } else if (command == RA02_MANUAL_COMMAND_SEND) {
                if (local_id != 1u) {
                    ESP_LOGW(TAG, "SEND is reserved for NODE_A in this bench profile");
                } else if (session_active) {
                    ESP_LOGW(TAG, "SEND rejected: a session is already active");
                } else {
                    const ltv_dtn_message_id_t id = {
                        .origin_id = local_id,
                        .sequence = serial.argument
                    };
                    ltv_dtn_message_t message = {0};
                    const ltv_dtn_queue_result_t found =
                        ltv_dtn_queue_get(&queue, id, &message);
                    ltv_link_packet_t data = {0};
                    if (found != LTV_DTN_QUEUE_OK ||
                        message.state != LTV_DTN_MESSAGE_PENDING) {
                        ESP_LOGW(TAG, "SEND rejected for seq=%" PRIu32
                                 ": message missing or state is not PENDING",
                                 serial.argument);
                    } else if (!ltv_link_session_start_data_durable_ack(
                                   &session, message.destination_id,
                                   message.id.sequence, message.content,
                                   message.content_len, &data)) {
                        ESP_LOGE(TAG, "Session start rejected; queue unchanged and no TX");
                    } else if (ltv_dtn_queue_persistence_mark_in_flight(
                                   &persistence, &queue, id) !=
                               LTV_DTN_PERSIST_OK) {
                        (void)ltv_link_session_abort(&session);
                        if (!reset_session(&session, &session_active,
                                           local_id, peer_id)) {
                            ret = ESP_ERR_INVALID_STATE;
                            break;
                        }
                        ESP_LOGE(TAG, "Could not commit IN_FLIGHT before TX; no RF attempt");
                    } else {
                        session_active = true;
                        has_active_message = true;
                        active_message_id = id;
                        ESP_LOGW(TAG, "Manual SEND selected id=(%u,%" PRIu32
                                 ") destination=%u content_len=%u state=IN_FLIGHT persisted=NVS; one attempt only",
                                 (unsigned)id.origin_id, id.sequence,
                                 (unsigned)message.destination_id,
                                 (unsigned)message.content_len);
                        const ltv_manual_tx_result_t sent =
                            ltv_manual_send_one_packet(&data, radio_in_rx);
                        radio_in_rx = sent.rx_active;
                        if (sent.result == ESP_OK && sent.physical_tx_done &&
                            ltv_link_session_tx_done(&session, now_us())) {
                            ESP_LOGI(TAG, "DATA TxDone; waiting up to 2000 ms for matching ACK");
                        } else {
                            (void)ltv_link_session_tx_failed(
                                &session, sent.result == ESP_ERR_TIMEOUT);
                            const ltv_dtn_persist_result_t failed =
                                mark_active_message_failed(
                                    &persistence, &queue, &has_active_message,
                                    active_message_id);
                            ret = sent.result == ESP_OK ? ESP_ERR_INVALID_STATE :
                                                          sent.result;
                            if (failed != LTV_DTN_PERSIST_OK) ret = ESP_FAIL;
                            break;
                        }
                    }
                }
            } else if (command == RA02_MANUAL_COMMAND_START ||
                       command == RA02_MANUAL_COMMAND_PING) {
                ESP_LOGW(TAG, "%s belongs to the earlier PING/PONG profile; use ADD and SEND <seq>",
                         command_name(command));
            }
        }

        uint8_t frame_buffer[RA02_RX_FRAME_MAX] = {0};
        ra02_radio_rx_event_t radio_event = {0};
        ret = ra02_radio_poll_frame(frame_buffer, sizeof(frame_buffer),
                                    &radio_event);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "RA-02 RX poll failed: %s", esp_err_to_name(ret));
            if (mark_active_message_failed(&persistence, &queue,
                                           &has_active_message,
                                           active_message_id) !=
                LTV_DTN_PERSIST_OK) {
                ESP_LOGE(TAG, "Could not persist interrupted message state");
            }
            break;
        }
        ltv_radio_event_t event = {0};
        if (!ra02_rx_translate(radio_event.kind, frame_buffer,
                               radio_event.length, radio_event.rssi_q4,
                               radio_event.snr_q4, &event)) {
            event.kind = LTV_EVENT_ERROR;
        }
        if (session_active) {
            const ltv_link_session_rx_result_t rx_result =
                ltv_link_session_receive(&session, &event, now_us());
            if (rx_result == LTV_LINK_SESSION_RX_DATA_ACCEPTED) {
                ltv_link_packet_t received_packet = {0};
                ltv_link_data_payload_t received_data = {0};
                if (!inbox_ready ||
                    !decode_received_data(&event, &received_packet,
                                          &received_data)) {
                    (void)ltv_link_session_storage_complete(&session, false,
                                                            now_us());
                    ESP_LOGE(TAG, "Validated DATA could not be decoded/stored; no durable ACK will be sent");
                } else {
                    log_received_data(&event, &received_packet, &received_data);
                    const ltv_dtn_persist_result_t stored =
                        ltv_dtn_queue_persistence_import_received(
                            &inbox_persistence, &inbox,
                            (ltv_dtn_message_id_t){
                                .origin_id = received_packet.sender_id,
                                .sequence = received_packet.sequence
                            },
                            received_data.destination_id,
                            received_data.content, received_data.content_len);
                    if (stored == LTV_DTN_PERSIST_OK ||
                        stored == LTV_DTN_PERSIST_DUPLICATE) {
                        if (!ltv_link_session_storage_complete(
                                &session, true, now_us())) {
                            ESP_LOGE(TAG, "Inbox commit completed but session refused storage confirmation; no ACK sent");
                            ret = ESP_ERR_INVALID_STATE;
                            break;
                        }
                        ESP_LOGI(TAG, "DATA durable record ready: id=(%u,%" PRIu32
                                 ") result=%s; ACK_DURABLE follows confirmed NVS record",
                                 (unsigned)received_packet.sender_id,
                                 received_packet.sequence,
                                 stored == LTV_DTN_PERSIST_DUPLICATE ?
                                     "IDENTICAL_DURABLE_DUPLICATE" :
                                     "NEW_ENTRY_COMMIT_CONFIRMED");
                    } else {
                        (void)ltv_link_session_storage_complete(&session, false,
                                                                now_us());
                        ESP_LOGE(TAG, "DATA not stored; no durable ACK sent: result=%s",
                                 ltv_dtn_persist_result_name(stored));
                    }
                }
            } else if (rx_result == LTV_LINK_SESSION_RX_DURABLE_ACK_ACCEPTED) {
                if (!has_active_message ||
                    ltv_dtn_queue_persistence_mark_acked_durable(
                        &persistence, &queue, active_message_id) !=
                        LTV_DTN_PERSIST_OK) {
                    ESP_LOGE(TAG, "Matching ACK_DURABLE accepted, but local ACKED_DURABLE snapshot was not committed; message remains IN_FLIGHT in RAM");
                    ret = ESP_ERR_INVALID_STATE;
                    break;
                }
                ESP_LOGI(TAG, "ACK_DURABLE VALID: message id=(%u,%" PRIu32
                         ") state=ACKED_DURABLE; local copy retained; NVS snapshot committed",
                         (unsigned)active_message_id.origin_id,
                         active_message_id.sequence);
                has_active_message = false;
            } else if (rx_result != LTV_LINK_SESSION_RX_NONE) {
                ESP_LOGW(TAG, "RX session result=%d IRQ=0x%02x",
                         (int)rx_result, radio_event.irq);
            }
            if (session.state == LTV_LINK_SESSION_ERROR) {
                if (mark_active_message_failed(
                        &persistence, &queue, &has_active_message,
                        active_message_id) != LTV_DTN_PERSIST_OK) {
                    ESP_LOGE(TAG, "Could not persist message failure after session error");
                }
                ret = ESP_ERR_INVALID_RESPONSE;
                break;
            }

            ltv_link_packet_t reply = {0};
            const ltv_link_session_action_t action =
                ltv_link_session_poll(&session, now_us(), &reply);
            if (action == LTV_LINK_SESSION_ACTION_SEND_DURABLE_ACK) {
                ESP_LOGW(TAG, "NVS commit confirmed; manual ARM consumed for one ACK_DURABLE attempt");
                const ltv_manual_tx_result_t sent =
                    ltv_manual_send_one_packet(&reply, radio_in_rx);
                radio_in_rx = sent.rx_active;
                if (sent.result == ESP_OK && sent.physical_tx_done &&
                    ltv_link_session_tx_done(&session, now_us())) {
                    ESP_LOGI(TAG, "ACK_DURABLE TxDone; positive response follows local NVS commit; no gateway/TV Box delivery implied");
                } else {
                    (void)ltv_link_session_tx_failed(
                        &session, sent.result == ESP_ERR_TIMEOUT);
                    ret = sent.result == ESP_OK ? ESP_ERR_INVALID_STATE :
                                                  sent.result;
                    break;
                }
            }

            if (ltv_link_session_is_terminal(&session)) {
                if (session.state == LTV_LINK_SESSION_TIMEOUT) {
                    if (mark_active_message_failed(
                            &persistence, &queue, &has_active_message,
                            active_message_id) != LTV_DTN_PERSIST_OK) {
                        ret = ESP_FAIL;
                        break;
                    }
                    ESP_LOGW(TAG, "Session timeout; message retained, no automatic retry");
                }
                ESP_LOGI(TAG, "Session terminal state=%d; ready for explicit next command",
                         (int)session.state);
                if (!reset_session(&session, &session_active, local_id, peer_id)) {
                    ret = ESP_ERR_INVALID_STATE;
                    break;
                }
            }
        } else if (event.kind == LTV_EVENT_RX ||
                   event.kind == LTV_EVENT_RX_BAD_LENGTH ||
                   event.kind == LTV_EVENT_TIMEOUT) {
            ESP_LOGD(TAG, "Radio event ignored without active ARM/SEND session kind=%d",
                     (int)event.kind);
        }

        const uint64_t current = now_us();
        if (current >= last_log_us &&
            current - last_log_us >= QUEUE_LOG_INTERVAL_US) {
            ESP_LOGI(TAG, "Queue service alive; session_active=%d count=%u",
                     session_active ? 1 : 0,
                     (unsigned)ltv_dtn_queue_count(&queue));
            last_log_us = current;
        }
    }

cleanup:
    if (uart_installed) (void)uart_driver_delete(UART_NUM_0);
    if (radio_in_rx) {
        const esp_err_t stop_result = ra02_radio_stop_receive();
        if (stop_result == ESP_OK) {
            ESP_LOGI(TAG, "Queue radio returned to LoRa standby");
        } else {
            ESP_LOGE(TAG, "Queue RX stop failed: %s", esp_err_to_name(stop_result));
            if (ret == ESP_OK) ret = stop_result;
        }
    }
    if (queue_ready) log_queue(&queue);
    else ESP_LOGE(TAG, "Queue unavailable; stored NVS bytes were left untouched");
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Manual queue service ended with %s", esp_err_to_name(ret));
    }
    ra02_radio_deinit();
    if (inbox_nvs_opened) ltv_dtn_queue_nvs_close(&inbox_nvs_backend);
    if (nvs_opened) ltv_dtn_queue_nvs_close(&nvs_backend);
    ESP_LOGI(TAG, "Queue service ended; sender ACKED_DURABLE records peer inbox commit only, not gateway delivery");
}

#endif
