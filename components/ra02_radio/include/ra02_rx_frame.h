#ifndef RA02_RX_FRAME_H
#define RA02_RX_FRAME_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#define RA02_RX_IRQ_TIMEOUT   0x80u
#define RA02_RX_IRQ_DONE      0x40u
#define RA02_RX_IRQ_CRC_ERROR 0x20u
#define RA02_RX_FRAME_MAX     64u

typedef enum {
    RA02_RX_NO_EVENT = 0,
    RA02_RX_FRAME,
    RA02_RX_CRC_ERROR,
    RA02_RX_BAD_LENGTH,
    RA02_RX_TIMEOUT
} ra02_rx_kind_t;

/* Explicit-header RX requires an actual payload CRC and a bounded length. */
ra02_rx_kind_t ra02_rx_classify(uint8_t irq, uint8_t payload_length,
                                size_t buffer_capacity, bool crc_present);

/* Estimates for SX1278 at LF (433 MHz). Quarter dB units avoid float.
 * Packet RSSI uses LF offset -164 dBm and negative SNR correction.
 * These are indicative chipset figures, not calibrated RF measurements.
 */
int16_t ra02_rx_snr_q4(uint8_t raw_snr);
int16_t ra02_rx_rssi_q4(uint8_t raw_pkt_rssi, uint8_t raw_snr);

#endif
