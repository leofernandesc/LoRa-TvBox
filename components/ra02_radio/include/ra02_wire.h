#ifndef RA02_WIRE_H
#define RA02_WIRE_H

#include <stdbool.h>
#include <stdint.h>

#define RA02_SX127X_REG_VERSION       (0x42u)
#define RA02_SX127X_REG_OP_MODE       (0x01u)
#define RA02_SX127X_REG_IRQ_FLAGS     (0x12u)
#define RA02_SX127X_REG_DIO_MAPPING1  (0x40u)
#define RA02_SX127X_VERSION_VALUE     (0x12u)

/* Only permitted SX127x mode writes for this RX-only bench stage:
 * FSK sleep -> LoRa sleep -> LoRa standby, plus continuous LoRa RX.
 * None of these modes enables the transmitter or PA.
 */
#define RA02_SX127X_FSK_SLEEP   (0x08u)
#define RA02_SX127X_LORA_SLEEP  (0x88u)
#define RA02_SX127X_LORA_STDBY  (0x89u)
#define RA02_SX127X_LORA_RXCONT (0x8du)

void ra02_wire_make_read(uint8_t reg, uint8_t frame[2]);
void ra02_wire_make_write(uint8_t reg, uint8_t value, uint8_t frame[2]);
bool ra02_wire_is_expected_version(uint8_t value);
bool ra02_wire_is_safe_mode_write(uint8_t reg, uint8_t value);
bool ra02_wire_matches_mode(uint8_t observed, uint8_t intended);

#endif
