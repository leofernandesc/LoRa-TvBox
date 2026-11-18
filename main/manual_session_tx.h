#ifndef LTV_MANUAL_SESSION_TX_H
#define LTV_MANUAL_SESSION_TX_H

#include <stdbool.h>

#include "esp_err.h"
#include "link_packet.h"

typedef struct {
    esp_err_t result;
    bool rx_active;
    bool physical_tx_done;
} ltv_manual_tx_result_t;

/* One caller-authorized frame attempt using the validated RA-02 sequence. */
ltv_manual_tx_result_t ltv_manual_send_one_packet(
    const ltv_link_packet_t *packet, bool radio_was_in_rx);

#endif
