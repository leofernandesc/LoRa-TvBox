#include "ra02_manual_tx.h"

#include <string.h>

bool ra02_manual_tx_is_command(const char *line, size_t length)
{
    if (line == NULL) return false;
    return (length == 5u &&
            (memcmp(line, "PING\n", 5u) == 0 ||
             memcmp(line, "PING\r", 5u) == 0)) ||
           (length == 6u && memcmp(line, "PING\r\n", 6u) == 0);
}

bool ra02_manual_tx_is_low_power_config(uint8_t pa_config, uint8_t pa_dac)
{
    return pa_config == RA02_MANUAL_TX_PA_CONFIG &&
           pa_dac == RA02_MANUAL_TX_PA_DAC_DEFAULT;
}

bool ra02_manual_tx_irq_done(uint8_t flags)
{
    return (flags & RA02_MANUAL_TX_IRQ_DONE) != 0u;
}
