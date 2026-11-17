#ifndef RA02_RADIO_H
#define RA02_RADIO_H

#include <stdint.h>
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

/* Release SPI resources. LoRa standby is not a TX mode. */
void ra02_radio_deinit(void);

#endif
