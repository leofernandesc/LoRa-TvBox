#ifndef RA02_RX_ADAPTER_H
#define RA02_RX_ADAPTER_H

#include "ra02_rx_frame.h"
#include "link_transport.h"

/* Pure mapping of the existing RA-02 RX poll result to the generic event.
 * No SPI/GPIO and no transmission path; usable in native host tests.
 * For 44..64-byte FIFO frames, only length is forwarded, never truncated
 * payload, so link_rx rejects the oversized frame without reading bytes.
 */
bool ra02_rx_translate(ra02_rx_kind_t kind, const uint8_t *fifo_bytes,
                       size_t fifo_length, int16_t rssi_q4, int16_t snr_q4,
                       ltv_radio_event_t *event);

#endif
