#ifndef RA02_TX_SHADOW_H
#define RA02_TX_SHADOW_H

/* Stage 2B.2G: modeled SX1278 TX handshake, not a hardware driver.
 * This header/source are never linked into ESP-IDF; physical TX is absent.
 */
#if !defined(LTV_BENCH_HOST_TX_SIM_ONLY) || defined(ESP_PLATFORM)
#error "SX1278 TX shadow is strictly host simulation, never ESP-IDF"
#endif

#include "link_transport.h"

enum {
    RA02_SHADOW_LORA_STANDBY = 0x89u,
    RA02_SHADOW_LORA_TX = 0x8bu,
    RA02_SHADOW_TX_DONE = 0x08u,
    RA02_SHADOW_DIO0_RX_DONE = 0x00u,
    RA02_SHADOW_DIO0_TX_DONE = 0x40u
};

typedef struct {
    bool initialized, prepared, pending;
    bool fail_stage, fail_send, fail_safe, fail_irq_standby;
    uint8_t op_mode, dio_mapping1, irq_flags;
    uint8_t fifo[LTV_LINK_FRAME_MAX];
    size_t length;
    uint32_t sent, completed, safe_calls;
} ra02_tx_shadow_t;

/* Host-only port with simulated registers/FIFO. No SPI, GPIO, PA or RF. */
ltv_radio_port_t ra02_tx_shadow_port(ra02_tx_shadow_t *shadow);
/* Models IRQ, standby confirmation and mapping restoration. Event is SIMULATED. */
ltv_radio_result_t ra02_tx_shadow_on_irq(ra02_tx_shadow_t *shadow,
                                         uint8_t irq_flags,
                                         ltv_radio_event_t *event);

#endif
