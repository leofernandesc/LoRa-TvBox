#include "ra02_tx_shadow.h"

#include <string.h>

static ltv_radio_result_t shadow_command(void *context, ltv_radio_command_t cmd,
                                          const uint8_t *bytes, size_t size)
{
    ra02_tx_shadow_t *r = context;
    if (r == NULL) return LTV_RADIO_INVALID;
    if (cmd == LTV_RADIO_SAFE) {
        ++r->safe_calls;
        if (r->fail_safe) return LTV_RADIO_IO; /* State is NOT declared safe. */
        r->op_mode = RA02_SHADOW_LORA_STANDBY;
        r->dio_mapping1 &= 0x3fu;
        r->irq_flags &= (uint8_t)~RA02_SHADOW_TX_DONE;
        r->pending = r->prepared = false;
        return LTV_RADIO_OK;
    }
    if (cmd == LTV_RADIO_INIT) {
        if (r->pending) return LTV_RADIO_BUSY;
        r->initialized = true;
        r->prepared = false;
        r->op_mode = RA02_SHADOW_LORA_STANDBY;
        r->dio_mapping1 = RA02_SHADOW_DIO0_RX_DONE;
        r->irq_flags = 0u;
        return LTV_RADIO_OK;
    }
    if (!r->initialized) return LTV_RADIO_INVALID;
    if (r->pending || r->op_mode != RA02_SHADOW_LORA_STANDBY)
        return LTV_RADIO_BUSY;
    if (cmd == LTV_RADIO_PREPARE) {
        if (bytes == NULL || size < LTV_LINK_HEADER_BYTES ||
            size > sizeof(r->fifo)) return LTV_RADIO_INVALID;
        if (r->fail_stage) return LTV_RADIO_IO;
        memcpy(r->fifo, bytes, size);
        r->length = size;
        r->prepared = true;
        return LTV_RADIO_OK;
    }
    if (cmd != LTV_RADIO_SEND || !r->prepared) return LTV_RADIO_INVALID;
    if (r->fail_send) return LTV_RADIO_IO;
    /* Register values BELOW are simulated data fields, not hardware writes.
     * The future driver must independently implement/verify FIFO rewind,
     * TxDone clearing, DIO0 mapping, mode transition and safe return.
     * There is intentionally no PA value or power-control API here. */
    r->irq_flags &= (uint8_t)~RA02_SHADOW_TX_DONE;
    r->dio_mapping1 = (uint8_t)((r->dio_mapping1 & 0x3fu) |
                                RA02_SHADOW_DIO0_TX_DONE);
    r->op_mode = RA02_SHADOW_LORA_TX;
    r->prepared = false;
    r->pending = true;
    ++r->sent;
    return LTV_RADIO_OK;
}

ltv_radio_port_t ra02_tx_shadow_port(ra02_tx_shadow_t *shadow)
{
    return (ltv_radio_port_t){shadow, true, shadow_command};
}

ltv_radio_result_t ra02_tx_shadow_on_irq(ra02_tx_shadow_t *r,
                                         uint8_t flags, ltv_radio_event_t *event)
{
    if (r == NULL || event == NULL) return LTV_RADIO_INVALID;
    *event = (ltv_radio_event_t){0};
    if (!r->pending || r->op_mode != RA02_SHADOW_LORA_TX)
        return LTV_RADIO_INVALID;
    r->irq_flags = flags;
    if (!(flags & RA02_SHADOW_TX_DONE)) return LTV_RADIO_BUSY;
    if (r->fail_irq_standby) return LTV_RADIO_IO;
    r->op_mode = RA02_SHADOW_LORA_STANDBY;
    r->dio_mapping1 &= 0x3fu;
    r->irq_flags &= (uint8_t)~RA02_SHADOW_TX_DONE;
    r->pending = false;
    ++r->completed;
    *event = (ltv_radio_event_t){.kind = LTV_EVENT_DONE, .simulated = true};
    return LTV_RADIO_OK;
}
