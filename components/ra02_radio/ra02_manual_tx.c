#include "ra02_manual_tx.h"

#include <string.h>

static bool parse_id_argument(const ra02_manual_tx_input_t *input,
                              const char *verb, size_t verb_len,
                              uint32_t *value)
{
    if (input->used <= verb_len + 1u ||
        memcmp(input->line, verb, verb_len) != 0 ||
        input->line[verb_len] != ' ') {
        return false;
    }
    size_t i = verb_len;
    while (i < input->used && input->line[i] == ' ') ++i;
    if (i == input->used) return false;
    uint32_t parsed = 0u;
    for (; i < input->used; ++i) {
        const char ch = input->line[i];
        if (ch < '0' || ch > '9') return false;
        const uint32_t digit = (uint32_t)(ch - '0');
        if (parsed > (UINT32_MAX - digit) / 10u) return false;
        parsed = parsed * 10u + digit;
    }
    if (parsed == 0u) return false;
    *value = parsed;
    return true;
}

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
        uint32_t argument = 0u;
        if (!input->discard) {
            if (input->used == 4u && memcmp(input->line, "PING", 4u) == 0)
                command = RA02_MANUAL_COMMAND_PING;
            else if (input->used == 3u && memcmp(input->line, "ARM", 3u) == 0)
                command = RA02_MANUAL_COMMAND_ARM;
            else if (input->used == 5u && memcmp(input->line, "START", 5u) == 0)
                command = RA02_MANUAL_COMMAND_START;
            else if (input->used == 5u && memcmp(input->line, "ABORT", 5u) == 0)
                command = RA02_MANUAL_COMMAND_ABORT;
            else if (input->used == 3u && memcmp(input->line, "ADD", 3u) == 0)
                command = RA02_MANUAL_COMMAND_ADD;
            else if (input->used == 4u && memcmp(input->line, "LIST", 4u) == 0)
                command = RA02_MANUAL_COMMAND_LIST;
            else if (input->used == 5u && memcmp(input->line, "INBOX", 5u) == 0)
                command = RA02_MANUAL_COMMAND_INBOX;
            else if (parse_id_argument(input, "SEND", 4u, &argument))
                command = RA02_MANUAL_COMMAND_SEND;
            else if (parse_id_argument(input, "STATUS", 6u, &argument))
                command = RA02_MANUAL_COMMAND_STATUS;
            else if (parse_id_argument(input, "DROP", 4u, &argument))
                command = RA02_MANUAL_COMMAND_DROP;
        }
        input->used = 0u;
        input->discard = false;
        input->argument = command == RA02_MANUAL_COMMAND_NONE ? 0u : argument;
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
