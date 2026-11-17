#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "ra02_rx_profile.h"

int main(void)
{
    ra02_rx_profile_t p = {0};
    assert(!ra02_rx_profile_make(RA02_BENCH_CENTER_HZ, NULL));
    assert(!ra02_rx_profile_make(0u, &p));
    assert(!ra02_rx_profile_make(433000000u, &p));
    assert(!ra02_rx_profile_make(435000000u, &p));
    assert(!ra02_rx_profile_make(432999999u, &p));
    assert(!ra02_rx_profile_make(435000001u, &p));
    assert(ra02_rx_profile_make(433062500u, &p));
    assert(ra02_rx_profile_make(434937500u, &p));
    assert(ra02_rx_profile_make(RA02_BENCH_CENTER_HZ, &p));
    assert(p.center_hz == 433920000u);
    assert(p.frf[0] == 0x6cu && p.frf[1] == 0x7au && p.frf[2] == 0xe1u);
    assert(p.modem_config_1 == 0x72u);
    assert(p.modem_config_2 == 0x74u);
    assert(p.modem_config_3 == 0x04u);
    assert(p.preamble_lsb == 0x08u);
    assert(p.sync_word == 0x12u);
    assert(p.max_payload == 64u);

    for (unsigned r = 0; r <= 255u; ++r) {
        const uint8_t reg = (uint8_t)r;
        if (ra02_rx_profile_register_allowed(reg)) {
            assert(reg != 0x01u); /* mode is controlled separately */
            assert(reg != 0x09u); /* PA power MUST NOT be writable */
            assert(reg != 0x00u); /* FIFO TX data MUST NOT be writable */
            assert(reg != 0x0eu); /* TX FIFO base MUST NOT be writable */
        }
    }
    assert(ra02_rx_profile_register_allowed(0x1du));
    assert(!ra02_rx_profile_register_allowed(0x09u));
    assert(!ra02_rx_profile_register_allowed(0x12u)); /* IRQ W1C is separate */
    puts("PASS: constrained SX1278 RX profile / FRF / register whitelist");
    return 0;
}
