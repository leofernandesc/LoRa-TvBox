#include "link_transport.h"
ltv_radio_result_t ltv_radio_tx_unavailable(void *context, ltv_radio_command_t cmd,
                                           const uint8_t *bytes, size_t size)
{
    (void)context; (void)bytes; (void)size;
    /* No hardware access, no evidence flags, no compile-time RF enable switch. */
    return cmd == LTV_RADIO_SAFE ? LTV_RADIO_OK : LTV_RADIO_UNSUPPORTED;
}
