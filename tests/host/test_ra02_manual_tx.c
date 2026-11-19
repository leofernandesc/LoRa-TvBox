#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "ra02_manual_tx.h"

static ra02_manual_command_t feed_line(ra02_manual_tx_input_t *input,
                                       const char *line)
{
    ra02_manual_command_t command = RA02_MANUAL_COMMAND_NONE;
    for (size_t i = 0u; line[i] != '\0'; ++i) {
        const ra02_manual_command_t parsed =
            ra02_manual_command_feed(input, line[i]);
        if (parsed != RA02_MANUAL_COMMAND_NONE) command = parsed;
    }
    return command;
}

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
    ra02_manual_tx_input_t input = {0};
    const char overlong[] = "0123456789ABPING\r\nPINGextra\n";
    for (size_t i = 0; i < sizeof(overlong) - 1u; ++i) {
        assert(!ra02_manual_tx_feed(&input, overlong[i]));
    }
    assert(!ra02_manual_tx_feed(&input, 'P'));
    assert(!ra02_manual_tx_feed(&input, 'I'));
    assert(!ra02_manual_tx_feed(&input, 'N'));
    assert(!ra02_manual_tx_feed(&input, 'G'));
    assert(ra02_manual_tx_feed(&input, '\r'));
    assert(!ra02_manual_tx_feed(&input, '\n'));
    input = (ra02_manual_tx_input_t){0};
    assert(ra02_manual_command_feed(&input, 'A') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'R') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'M') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, '\n') == RA02_MANUAL_COMMAND_ARM);
    assert(ra02_manual_command_feed(&input, 'S') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'T') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'A') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'R') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'T') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, '\r') == RA02_MANUAL_COMMAND_START);
    assert(ra02_manual_command_feed(&input, '\n') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'A') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'R') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'M') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'x') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, '\n') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'A') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'B') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'O') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'R') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'T') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, '\n') == RA02_MANUAL_COMMAND_ABORT);
    assert(ra02_manual_command_feed(NULL, 'x') == RA02_MANUAL_COMMAND_NONE);
    input = (ra02_manual_tx_input_t){0};
    const char invalid_long[] = "START-too-long\n";
    for (size_t i = 0; i < sizeof(invalid_long) - 1u; ++i) {
        assert(ra02_manual_command_feed(&input, invalid_long[i]) ==
               RA02_MANUAL_COMMAND_NONE);
    }
    assert(ra02_manual_command_feed(&input, 'A') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'R') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, 'M') == RA02_MANUAL_COMMAND_NONE);
    assert(ra02_manual_command_feed(&input, '\n') == RA02_MANUAL_COMMAND_ARM);
    assert(ra02_manual_tx_is_low_power_config(0x80u, 0x84u));
    assert(!ra02_manual_tx_is_low_power_config(0x8fu, 0x84u));
    assert(!ra02_manual_tx_is_low_power_config(0x80u, 0x87u));
    assert(!ra02_manual_tx_irq_done(0x00u));
    assert(ra02_manual_tx_irq_done(0x08u));
    assert(ra02_manual_tx_irq_done(0x48u));
    assert(RA02_MANUAL_TX_TIMEOUT_MS == 500u);

    input = (ra02_manual_tx_input_t){0};
    assert(feed_line(&input, "ADD\n") == RA02_MANUAL_COMMAND_ADD);
    assert(feed_line(&input, "LIST\n") == RA02_MANUAL_COMMAND_LIST);
    assert(feed_line(&input, "INBOX\n") == RA02_MANUAL_COMMAND_INBOX);
    assert(feed_line(&input, "SEND 12\r") == RA02_MANUAL_COMMAND_SEND);
    assert(input.argument == 12u);
    assert(feed_line(&input, "STATUS 4294967295\n") ==
           RA02_MANUAL_COMMAND_STATUS);
    assert(input.argument == UINT32_MAX);
    assert(feed_line(&input, "DROP 2\n") == RA02_MANUAL_COMMAND_DROP);
    assert(input.argument == 2u);
    assert(feed_line(&input, "SEND 0\n") == RA02_MANUAL_COMMAND_NONE);
    assert(feed_line(&input, "SEND +1\n") == RA02_MANUAL_COMMAND_NONE);
    assert(feed_line(&input, "SEND 4294967296\n") == RA02_MANUAL_COMMAND_NONE);
    assert(feed_line(&input, "STATUS 1 extra\n") == RA02_MANUAL_COMMAND_NONE);
    const char overlong_queue_command[] = "SEND 1234567890123456789012345\n";
    assert(feed_line(&input, overlong_queue_command) == RA02_MANUAL_COMMAND_NONE);
    assert(feed_line(&input, "ARM\n") == RA02_MANUAL_COMMAND_ARM);
    puts("PASS: RF manual command, +2 dBm PA guard, TxDone policy (HOST ONLY)");
    return 0;
}
