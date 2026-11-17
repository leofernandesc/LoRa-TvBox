#ifndef RA02_RADIO_H
#define RA02_RADIO_H

#include <stdint.h>
#include "esp_err.h"

/* Reset and read SX127x RegVersion only; never enables a radio transmission.
 * On error, the last register byte (if any) is still returned for diagnosis.
 */
esp_err_t ra02_radio_probe(uint8_t *version);

/* Safe to call after success or failure; releases any acquired SPI resources. */
void ra02_radio_deinit(void);

#endif
