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

ra02_manual_command_t ra02_manual_command_feed(ra02_manual_tx_input_t *input,
                                                char ch)
{
    if (input == NULL) return RA02_MANUAL_COMMAND_NONE;
    if (ch == '\r' || ch == '\n') {
        ra02_manual_command_t command = RA02_MANUAL_COMMAND_NONE;
        if (!input->discard) {
            if (input->used == 4u && memcmp(input->line, "PING", 4u) == 0)
                command = RA02_MANUAL_COMMAND_PING;
            else if (input->used == 3u && memcmp(input->line, "ARM", 3u) == 0)
                command = RA02_MANUAL_COMMAND_ARM;
            else if (input->used == 5u && memcmp(input->line, "START", 5u) == 0)
                command = RA02_MANUAL_COMMAND_START;
            else if (input->used == 5u && memcmp(input->line, "ABORT", 5u) == 0)
                command = RA02_MANUAL_COMMAND_ABORT;
        }
        input->used = 0u;
        input->discard = false;
        return command;
    }
    if (input->used >= sizeof(input->line) - 1u) input->discard = true;
    if (!input->discard) input->line[input->used++] = ch;
    return RA02_MANUAL_COMMAND_NONE;
}

bool ra02_manual_tx_feed(ra02_manual_tx_input_t *input, char ch)
{
    return ra02_manual_command_feed(input, ch) == RA02_MANUAL_COMMAND_PING;
}

bool ra02_manual_tx_irq_done(uint8_t flags)
{
    return (flags & RA02_MANUAL_TX_IRQ_DONE) != 0u;
}
