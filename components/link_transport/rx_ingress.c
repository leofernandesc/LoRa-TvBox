#include "link_rx.h"

#include <string.h>

bool ltv_link_rx_init(ltv_link_rx_t *rx, uint16_t expected_peer_id)
{
    if (rx == NULL || expected_peer_id == 0u) return false;
    memset(rx, 0, sizeof(*rx));
    rx->tracker.expected_peer_id = expected_peer_id;
    return true;
}

bool ltv_link_rx_ingest(ltv_link_rx_t *rx, const ltv_radio_event_t *event,
                        ltv_link_rx_outcome_t *outcome)
{
    if (rx == NULL || event == NULL || outcome == NULL ||
        rx->tracker.expected_peer_id == 0u) return false;
    *outcome = (ltv_link_rx_outcome_t){
        .result = LTV_RX_NONE, .length = event->length,
        .rssi_q4 = event->rssi_q4, .snr_q4 = event->snr_q4,
        .simulated = event->simulated
    };
    switch (event->kind) {
    case LTV_EVENT_NONE:
        return true;
    case LTV_EVENT_RX_BAD_LENGTH:
        ++rx->bad_lengths;
        outcome->result = LTV_RX_BAD_LENGTH;
        return true;
    case LTV_EVENT_RX:
        if (!event->crc_ok) {
            ++rx->crc_errors;
            outcome->result = LTV_RX_CRC_ERROR;
            return true;
        }
        /* Check bounds before accessing data: the radio may report 44..64
         * bytes, but the experimental link codec supports only 11..43. */
        if (event->length < LTV_LINK_HEADER_BYTES ||
            event->length > sizeof(event->bytes)) {
            ++rx->malformed;
            outcome->result = LTV_RX_MALFORMED;
            outcome->decode_error = LTV_LINK_DECODE_LENGTH;
            return true;
        }
        outcome->decode_error = ltv_link_packet_decode(event->bytes,
                                                       event->length,
                                                       &outcome->packet);
        if (outcome->decode_error != LTV_LINK_DECODE_OK) {
            ++rx->malformed;
            outcome->result = LTV_RX_MALFORMED;
            return true;
        }
        switch (ltv_link_tracker_observe(&rx->tracker, &outcome->packet)) {
        case LTV_LINK_TRACK_ACCEPTED:
            outcome->result = LTV_RX_ACCEPTED;
            break;
        case LTV_LINK_TRACK_DUPLICATE_OR_OLD:
            outcome->result = LTV_RX_DUPLICATE_OR_OLD;
            break;
        case LTV_LINK_TRACK_UNEXPECTED_PEER:
        default:
            ++rx->unexpected_peer;
            outcome->result = LTV_RX_UNEXPECTED_PEER;
            break;
        }
        return true;
    case LTV_EVENT_TIMEOUT:
        ++rx->timeouts;
        outcome->result = LTV_RX_TIMEOUT;
        return true;
    case LTV_EVENT_ERROR:
        ++rx->radio_errors;
        outcome->result = LTV_RX_RADIO_ERROR;
        return true;
    case LTV_EVENT_DONE: /* TxDone is forbidden in this RX-only path. */
    default:
        ++rx->invalid_events;
        outcome->result = LTV_RX_INVALID_EVENT;
        return true;
    }
}
