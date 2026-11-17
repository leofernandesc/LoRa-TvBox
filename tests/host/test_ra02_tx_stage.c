#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ra02_tx_stage.h"

int main(void)
{
    assert(ra02_tx_stage_config_write_allowed(0x0eu, 0x80u));
    assert(ra02_tx_stage_config_write_allowed(0x0du, 0x80u));
    assert(ra02_tx_stage_config_write_allowed(0x22u, 11u));
    assert(ra02_tx_stage_config_write_allowed(0x22u, 15u));
    assert(ra02_tx_stage_config_write_allowed(0x22u, 43u));
    assert(!ra02_tx_stage_config_write_allowed(0x22u, 0u));
    assert(!ra02_tx_stage_config_write_allowed(0x22u, 44u));
    assert(!ra02_tx_stage_config_write_allowed(0x0eu, 0u));
    assert(!ra02_tx_stage_config_write_allowed(0x0du, 0u));
    for (unsigned reg = 0u; reg <= 255u; ++reg) {
        if (reg != 0x0eu && reg != 0x0du && reg != 0x22u) {
            assert(!ra02_tx_stage_config_write_allowed((uint8_t)reg, 0x80u));
        }
    }
    uint8_t packet[RA02_TX_STAGE_MAX_BYTES] = {0};
    for (size_t i = 0; i < sizeof(packet); ++i) packet[i] = (uint8_t)i;
    uint8_t burst[RA02_TX_STAGE_SPI_BYTES] = {0};
    assert(ra02_tx_stage_write_burst(NULL, 15u, 0u, burst) == 0u);
    assert(ra02_tx_stage_write_burst(packet, 15u, 0u, NULL) == 0u);
    assert(ra02_tx_stage_write_burst(packet, 10u, 0u, burst) == 0u);
    assert(ra02_tx_stage_write_burst(packet, 44u, 0u, burst) == 0u);
    assert(ra02_tx_stage_write_burst(packet, 15u, 15u, burst) == 0u);

    assert(ra02_tx_stage_write_burst(packet, 15u, 0u, burst) == 16u);
    assert(burst[0] == 0x80u);
    assert(memcmp(burst + 1u, packet, 15u) == 0);
    assert(ra02_tx_stage_write_burst(packet, 43u, 0u, burst) == 17u);
    assert(memcmp(burst + 1u, packet, 16u) == 0);
    assert(ra02_tx_stage_write_burst(packet, 43u, 16u, burst) == 17u);
    assert(memcmp(burst + 1u, packet + 16u, 16u) == 0);
    assert(ra02_tx_stage_write_burst(packet, 43u, 32u, burst) == 12u);
    assert(memcmp(burst + 1u, packet + 32u, 11u) == 0);
    for (size_t i = 12u; i < sizeof(burst); ++i) assert(burst[i] == 0u);
    puts("PASS: TX FIFO staging command guard, SPI bursts and length bounds");
    return 0;
}
