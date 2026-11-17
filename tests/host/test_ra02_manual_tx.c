#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ra02_manual_tx.h"

int main(void)
{
    assert(ra02_manual_tx_is_command("PING\n", 5u));
    assert(ra02_manual_tx_is_command("PING\r", 5u));
    assert(ra02_manual_tx_is_command("PING\r\n", 6u));
    assert(!ra02_manual_tx_is_command("PING", 4u));
    assert(!ra02_manual_tx_is_command("ping\n", 5u));
    assert(!ra02_manual_tx_is_command("PING PING\n", 10u));
    assert(!ra02_manual_tx_is_command("PING\nPING\n", 10u));
    assert(!ra02_manual_tx_is_command(NULL, 5u));
    assert(ra02_manual_tx_is_low_power_config(0x80u, 0x84u));
    assert(!ra02_manual_tx_is_low_power_config(0x8fu, 0x84u));
    assert(!ra02_manual_tx_is_low_power_config(0x80u, 0x87u));
    assert(!ra02_manual_tx_irq_done(0x00u));
    assert(ra02_manual_tx_irq_done(0x08u));
    assert(ra02_manual_tx_irq_done(0x48u));
    assert(RA02_MANUAL_TX_TIMEOUT_MS == 500u);
    puts("PASS: RF manual command, +2 dBm PA guard, TxDone policy (HOST ONLY)");
    return 0;
}
