#include "ra02_rx_adapter.h"

#include <string.h>

bool ra02_rx_translate(ra02_rx_kind_t kind, const uint8_t *fifo_bytes,
                       size_t fifo_length, int16_t rssi_q4, int16_t snr_q4,
                       ltv_radio_event_t *event)
{
    if (event == NULL) return false;
    *event = (ltv_radio_event_t){0};
    switch (kind) {
    case RA02_RX_NO_EVENT:
        event->kind = LTV_EVENT_NONE;
        return true;
    case RA02_RX_CRC_ERROR:
        event->kind = LTV_EVENT_RX;
        event->crc_ok = false;
        return true;
    case RA02_RX_BAD_LENGTH:
        event->kind = LTV_EVENT_RX_BAD_LENGTH;
        return true;
    case RA02_RX_TIMEOUT:
        event->kind = LTV_EVENT_TIMEOUT;
        return true;
    case RA02_RX_FRAME:
        if (fifo_bytes == NULL || fifo_length == 0u ||
            fifo_length > RA02_RX_FRAME_MAX) return false;
        event->kind = LTV_EVENT_RX;
        event->crc_ok = true;
        event->length = fifo_length;
        event->rssi_q4 = rssi_q4;
        event->snr_q4 = snr_q4;
        /* Never silently truncate a frame. Ingest rejects size >43. */
        if (fifo_length <= sizeof(event->bytes))
            memcpy(event->bytes, fifo_bytes, fifo_length);
        return true;
    default:
        return false;
    }
}
