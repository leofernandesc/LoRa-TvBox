#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "ra02_wire.h"

int main(void)
{
    uint8_t frame[2] = {0xffu, 0xffu};
    ra02_wire_make_read(RA02_SX127X_REG_VERSION, frame);
    assert(frame[0] == 0x42u && frame[1] == 0x00u);
    ra02_wire_make_read(0xc2u, frame);
    assert(frame[0] == 0x42u && frame[1] == 0x00u);
    ra02_wire_make_read(0x42u, NULL);

    ra02_wire_make_write(RA02_SX127X_REG_OP_MODE, RA02_SX127X_LORA_STDBY, frame);
    assert(frame[0] == 0x81u && frame[1] == 0x89u);
    ra02_wire_make_write(0x42u, 0xabu, frame);
    assert(frame[0] == 0xc2u && frame[1] == 0xabu);
    ra02_wire_make_write(0x01u, 0x88u, NULL);

    assert(ra02_wire_is_expected_version(0x12u));
    assert(!ra02_wire_is_expected_version(0x00u));
    assert(!ra02_wire_is_expected_version(0xffu));
    assert(!ra02_wire_is_expected_version(0x22u));

    assert(ra02_wire_is_safe_mode_write(0x01u, 0x08u));
    assert(ra02_wire_is_safe_mode_write(0x01u, 0x88u));
    assert(ra02_wire_is_safe_mode_write(0x01u, 0x89u));
    assert(ra02_wire_is_safe_mode_write(0x01u, 0x8du));
    assert(!ra02_wire_is_safe_mode_write(0x01u, 0x8bu)); /* TX forbidden */
    for (unsigned v = 0u; v <= 255u; ++v) {
        if (v != 0x08u && v != 0x88u && v != 0x89u && v != 0x8du) {
            assert(!ra02_wire_is_safe_mode_write(0x01u, (uint8_t)v));
        }
    }
    for (unsigned r = 0u; r < 128u; ++r) {
        if (r != 0x01u) {
            assert(!ra02_wire_is_safe_mode_write((uint8_t)r, 0x89u));
        }
    }
    assert(ra02_wire_matches_mode(0x89u, RA02_SX127X_LORA_STDBY));
    assert(ra02_wire_matches_mode(0x8du, RA02_SX127X_LORA_RXCONT));
    assert(ra02_wire_matches_mode(0x88u, RA02_SX127X_LORA_SLEEP));
    assert(ra02_wire_matches_mode(0xabu, 0x8bu)); /* reserved bits 5:4 */
    assert(ra02_wire_matches_mode(0xbbu, 0x8bu)); /* reserved bits 5:4 */
    assert(!ra02_wire_matches_mode(0x8bu, RA02_SX127X_LORA_STDBY));
    assert(!ra02_wire_matches_mode(0x09u, RA02_SX127X_LORA_STDBY));
    assert(!ra02_wire_matches_mode(0xc9u, RA02_SX127X_LORA_STDBY));

    puts("PASS: SX127x SPI framing and fail-closed LoRa standby/RX policy");
    return 0;
}
