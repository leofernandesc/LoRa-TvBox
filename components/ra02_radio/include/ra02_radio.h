#ifndef RA02_RADIO_H
#define RA02_RADIO_H

#include <stddef.h>
#include <stdint.h>
#include "ra02_rx_frame.h"
#include "ra02_tx_stage.h"
#include "esp_err.h"

typedef struct {
    uint8_t version;
    uint8_t op_mode;
    uint8_t irq_flags;
    uint8_t dio_mapping1;
    int dio0_level;
} ra02_radio_status_t;

/* Reset and check SX127x RegVersion. No RF transmission. */
esp_err_t ra02_radio_probe(uint8_t *version);

/* FSK sleep -> LoRa sleep -> LoRa standby, checking each write by readback.
 * Requires successful probe; arbitrary register writes are NOT exposed.
 */
esp_err_t ra02_radio_enter_lora_standby(uint8_t *op_mode);

/* Read-only snapshot in LoRa standby; DIO0 is sampled (no ISR yet). */
esp_err_t ra02_radio_read_status(ra02_radio_status_t *status);

/* RX-only modem configuration: 433.920 MHz, BW125, SF7, CR4/5,
 * explicit header, CRC, 8-symbol preamble, public sync word.
 * No RF TX or PA control API exists. TX FIFO staging is a separate
 * non-transmitting, standby-only diagnostic.
 */
esp_err_t ra02_radio_prepare_receive(uint32_t *center_hz);
esp_err_t ra02_radio_start_receive(void);
esp_err_t ra02_radio_stop_receive(void);

/* Poll one RX event; only RxDone without CRC error reads the FIFO.
 * No TX path. Return error on SPI failure or unexpected TX IRQ.
 */
typedef struct {
    ra02_rx_kind_t kind;
    uint8_t irq;
    uint8_t length;
    int16_t snr_q4;
    int16_t rssi_q4;
} ra02_radio_rx_event_t;

esp_err_t ra02_radio_poll_frame(uint8_t *buffer, size_t capacity,
                                ra02_radio_rx_event_t *event);

/* Write a single experimental frame to the TX FIFO and verify by SPI.
 * Requires RX stopped and LoRa standby. NEVER enables RF transmission.
 */
esp_err_t ra02_radio_stage_tx_fifo(const uint8_t *frame, size_t frame_size,
                                   size_t *verified_bytes);

/* Compiled only for CONFIG_LTV_MANUAL_RF_PING=y, never in default images.
 * A physical TX is possible ONLY after explicit UART command in the manual
 * application and validated standby TX FIFO staging. One frame per call. */
#if defined(CONFIG_LTV_MANUAL_RF_PING)
esp_err_t ra02_radio_manual_tx_begin(void);
esp_err_t ra02_radio_manual_tx_poll(bool *done);
esp_err_t ra02_radio_manual_tx_stop(void);
#endif

/* Release SPI resources. LoRa standby is not a TX mode. */
void ra02_radio_deinit(void);

#endif
