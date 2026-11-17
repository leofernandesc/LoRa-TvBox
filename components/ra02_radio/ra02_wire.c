#include "ra02_wire.h"

void ra02_wire_make_read(uint8_t reg, uint8_t frame[2])
{
    if (frame == 0) {
        return;
    }
    frame[0] = (uint8_t)(reg & 0x7fu);
    frame[1] = 0x00u;
}

void ra02_wire_make_write(uint8_t reg, uint8_t value, uint8_t frame[2])
{
    if (frame == 0) {
        return;
    }
    frame[0] = (uint8_t)(reg | 0x80u);
    frame[1] = value;
}

bool ra02_wire_is_expected_version(uint8_t value)
{
    return value == RA02_SX127X_VERSION_VALUE;
}

bool ra02_wire_is_safe_mode_write(uint8_t reg, uint8_t value)
{
    return (reg == RA02_SX127X_REG_OP_MODE) &&
           (value == RA02_SX127X_FSK_SLEEP ||
            value == RA02_SX127X_LORA_SLEEP ||
            value == RA02_SX127X_LORA_STDBY ||
            value == RA02_SX127X_LORA_RXCONT);
}

bool ra02_wire_matches_mode(uint8_t observed, uint8_t intended)
{
    /* Ignore only reserved bits 5:4. */
    return (observed & 0xcfu) == (intended & 0xcfu);
}
