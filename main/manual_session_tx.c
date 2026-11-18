#include "manual_session_tx.h"

#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "link_packet.h"
#include "ra02_manual_tx.h"
#include "ra02_radio.h"

#define SESSION_POLL_MS (20u)

static const char *TAG = "ltv_session_tx";

static const char *packet_type_name(uint8_t type)
{
    switch (type) {
    case LTV_LINK_TYPE_PING: return "PING";
    case LTV_LINK_TYPE_PONG: return "PONG";
    case LTV_LINK_TYPE_DATA: return "DATA";
    case LTV_LINK_TYPE_ACK: return "ACK";
    default: return "UNKNOWN";
    }
}

ltv_manual_tx_result_t ltv_manual_send_one_packet(
    const ltv_link_packet_t *packet, bool radio_was_in_rx)
{
    ltv_manual_tx_result_t result = {
        .result = ESP_ERR_INVALID_ARG,
        .rx_active = radio_was_in_rx,
        .physical_tx_done = false
    };
    if (packet == NULL) return result;

    uint8_t frame[LTV_LINK_FRAME_MAX] = {0};
    size_t frame_size = 0u;
    if (!ltv_link_packet_encode(packet, frame, sizeof(frame), &frame_size)) {
        ESP_LOGE(TAG, "Session packet encode failed; no RF attempt");
        return result;
    }

    result.result = ra02_radio_stop_receive();
    if (result.result != ESP_OK) {
        ESP_LOGE(TAG, "RX stop before single TX attempt failed: %s",
                 esp_err_to_name(result.result));
        return result;
    }
    result.rx_active = false;

    size_t verified = 0u;
    result.result = ra02_radio_stage_tx_fifo(frame, frame_size, &verified);
    if (result.result != ESP_OK) {
        ESP_LOGE(TAG, "Session FIFO staging failed: %s; no retry",
                 esp_err_to_name(result.result));
        return result;
    }
    ESP_LOGI(TAG, "Session FIFO verified: bytes=%u", (unsigned)verified);

    result.result = ra02_radio_manual_tx_begin();
    if (result.result != ESP_OK) {
        ESP_LOGE(TAG, "Session TX start failed: %s; no retry",
                 esp_err_to_name(result.result));
        return result;
    }

    bool done = false;
    esp_err_t poll_result = ESP_OK;
    for (unsigned waited = 0u; waited < RA02_MANUAL_TX_TIMEOUT_MS;
         waited += SESSION_POLL_MS) {
        vTaskDelay(pdMS_TO_TICKS(SESSION_POLL_MS));
        poll_result = ra02_radio_manual_tx_poll(&done);
        if (poll_result != ESP_OK || done) break;
    }

    const esp_err_t standby_result = ra02_radio_manual_tx_stop();
    if (standby_result != ESP_OK) {
        result.result = standby_result;
        ESP_LOGE(TAG, "TX stop/standby failed: %s; radio cleanup required",
                 esp_err_to_name(standby_result));
        return result;
    }
    if (poll_result != ESP_OK) {
        result.result = poll_result;
        ESP_LOGE(TAG, "TxDone polling failed: %s; no retry",
                 esp_err_to_name(poll_result));
        return result;
    }
    if (!done) {
        result.result = ESP_ERR_TIMEOUT;
        ESP_LOGE(TAG, "TxDone timeout after %u ms; no retry",
                 RA02_MANUAL_TX_TIMEOUT_MS);
        return result;
    }

    result.physical_tx_done = true;
    if (packet->type == LTV_LINK_TYPE_PING ||
        packet->type == LTV_LINK_TYPE_PONG) {
        const uint32_t nonce = ((uint32_t)packet->payload[4] << 24) |
                               ((uint32_t)packet->payload[5] << 16) |
                               ((uint32_t)packet->payload[6] << 8) |
                               (uint32_t)packet->payload[7];
        ESP_LOGI(TAG, "PHYSICAL TxDone: type=%s bytes=%u seq=%" PRIu32
                 " nonce=%08" PRIx32,
                 packet_type_name(packet->type), (unsigned)frame_size,
                 packet->sequence, nonce);
    } else if (packet->type == LTV_LINK_TYPE_DATA) {
        ltv_link_data_payload_t data = {0};
        if (ltv_link_data_payload_decode(packet->payload, packet->payload_len,
                                         &data)) {
            ESP_LOGI(TAG, "PHYSICAL TxDone: DATA bytes=%u message_id=(%u,%" PRIu32
                     ") destination=%u content_len=%u",
                     (unsigned)frame_size, (unsigned)packet->sender_id,
                     packet->sequence, (unsigned)data.destination_id,
                     (unsigned)data.content_len);
        }
    } else if (packet->type == LTV_LINK_TYPE_ACK) {
        uint16_t origin = 0u;
        if (ltv_link_ack_payload_decode(packet->payload, packet->payload_len,
                                        &origin)) {
            ESP_LOGI(TAG, "PHYSICAL TxDone: ACK bytes=%u for_message_id=(%u,%" PRIu32 ")",
                     (unsigned)frame_size, (unsigned)origin, packet->sequence);
        }
    }

    result.result = ra02_radio_start_receive();
    if (result.result != ESP_OK) {
        ESP_LOGE(TAG, "RX restore after TxDone failed: %s",
                 esp_err_to_name(result.result));
        return result;
    }
    result.rx_active = true;
    return result;
}
