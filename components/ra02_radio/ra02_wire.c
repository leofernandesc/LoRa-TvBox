#include "ra02_wire.h"

void ra02_wire_make_read(uint8_t reg, uint8_t frame[2])
{
    if (frame == 0) {
        return;
    }
    frame[0] = (uint8_t)(reg & 0x7fu);
    frame[1] = 0x00u;
}

bool ra02_wire_is_expected_version(uint8_t value)
{
    return value == RA02_SX127X_VERSION_VALUE;
}
