#ifndef RA02_MANUAL_TX_H
#define RA02_MANUAL_TX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Only the explicit, opt-in prototype TX build consumes these constants.
 * SX1278 PA_BOOST output = 17 - (15 - OutputPower) = +2 dBm for 0x80.
 * Antenna gain and EIRP are not characterized by this register value. */
#define RA02_MANUAL_TX_PA_CONFIG (0x80u)
#define RA02_MANUAL_TX_PA_DAC_DEFAULT (0x84u)
#define RA02_MANUAL_TX_OP_MODE (0x8bu)
#define RA02_MANUAL_TX_DIO0_DONE (0x40u)
#define RA02_MANUAL_TX_IRQ_DONE (0x08u)
#define RA02_MANUAL_TX_TIMEOUT_MS (500u)

bool ra02_manual_tx_is_command(const char *line, size_t length);

typedef enum {
    RA02_MANUAL_COMMAND_NONE = 0,
    RA02_MANUAL_COMMAND_PING,
    RA02_MANUAL_COMMAND_ARM,
    RA02_MANUAL_COMMAND_START,
    RA02_MANUAL_COMMAND_ABORT,
    RA02_MANUAL_COMMAND_ADD,
    RA02_MANUAL_COMMAND_LIST,
    RA02_MANUAL_COMMAND_SEND,
    RA02_MANUAL_COMMAND_STATUS,
    RA02_MANUAL_COMMAND_DROP,
    RA02_MANUAL_COMMAND_INBOX
} ra02_manual_command_t;

typedef struct {
    char line[24];
    size_t used;
    uint32_t argument;
    bool discard;
} ra02_manual_tx_input_t;

/* Exact complete commands only; SEND/STATUS/DROP take a decimal message ID. */
ra02_manual_command_t ra02_manual_command_feed(ra02_manual_tx_input_t *input,
                                                char ch);
/* Backward-compatible PING-only parser used by the legacy manual image. */
bool ra02_manual_tx_feed(ra02_manual_tx_input_t *input, char ch);
bool ra02_manual_tx_is_low_power_config(uint8_t pa_config, uint8_t pa_dac);
bool ra02_manual_tx_irq_done(uint8_t flags);

#endif
