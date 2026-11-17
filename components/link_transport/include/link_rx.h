#ifndef LTV_LINK_RX_H
#define LTV_LINK_RX_H

#include "link_transport.h"

/* RX ingestion is common to physical and host events. It never commands TX. */
typedef enum {
    LTV_RX_NONE = 0,
    LTV_RX_ACCEPTED,
    LTV_RX_DUPLICATE_OR_OLD,
    LTV_RX_CRC_ERROR,
    LTV_RX_BAD_LENGTH,
    LTV_RX_MALFORMED,
    LTV_RX_UNEXPECTED_PEER,
    LTV_RX_TIMEOUT,
    LTV_RX_RADIO_ERROR,
    LTV_RX_INVALID_EVENT
} ltv_link_rx_result_t;

typedef struct {
    ltv_link_tracker_t tracker;
    uint32_t crc_errors;
    uint32_t bad_lengths;
    uint32_t malformed;
    uint32_t unexpected_peer;
    uint32_t timeouts;
    uint32_t radio_errors;
    uint32_t invalid_events;
} ltv_link_rx_t;

typedef struct {
    ltv_link_rx_result_t result;
    ltv_link_decode_result_t decode_error;
    ltv_link_packet_t packet; /* populated only on decoded RX frames */
    size_t length;
    int16_t rssi_q4, snr_q4;
    bool simulated;
} ltv_link_rx_outcome_t;

bool ltv_link_rx_init(ltv_link_rx_t *rx, uint16_t expected_peer_id);
/* Returns false only on invalid API arguments/uninitialized tracker. */
bool ltv_link_rx_ingest(ltv_link_rx_t *rx, const ltv_radio_event_t *event,
                        ltv_link_rx_outcome_t *outcome);

#endif
