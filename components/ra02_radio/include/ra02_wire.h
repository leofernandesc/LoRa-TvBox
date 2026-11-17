#ifndef RA02_WIRE_H
#define RA02_WIRE_H

#include <stdbool.h>
#include <stdint.h>

#define RA02_SX127X_REG_VERSION (0x42u)
#define RA02_SX127X_VERSION_VALUE (0x12u)

/* SX127x SPI read: address bit 7 = 0, followed by a dummy byte. */
void ra02_wire_make_read(uint8_t reg, uint8_t frame[2]);
bool ra02_wire_is_expected_version(uint8_t value);

#endif
