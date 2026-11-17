#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "ra02_wire.h"

int main(void)
{
    uint8_t frame[2] = {0xff, 0xff};
    ra02_wire_make_read(RA02_SX127X_REG_VERSION, frame);
    assert(frame[0] == 0x42);
    assert(frame[1] == 0x00);

    ra02_wire_make_read(0xc2, frame);
    assert(frame[0] == 0x42);  /* Read must clear the SPI write bit. */
    assert(frame[1] == 0x00);

    ra02_wire_make_read(0x42, NULL); /* Safe no-op */
    assert(ra02_wire_is_expected_version(0x12));
    assert(!ra02_wire_is_expected_version(0x00));
    assert(!ra02_wire_is_expected_version(0xff));
    assert(!ra02_wire_is_expected_version(0x22));

    puts("PASS: RA-02 SPI read frame and RegVersion checks (host)");
    return 0;
}
