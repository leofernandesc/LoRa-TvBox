#ifndef LTV_BENCH_TX_PLAN_H
#define LTV_BENCH_TX_PLAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "link_packet.h"

/* Stage 2B.2B: offline preparation only, no radio driver or TX authorization.
 * Fixed peer-to-peer PHY for planning: SF7, BW125 kHz, CR4/5,
 * explicit header, PHY CRC on, 8-symbol preamble, no low-data-rate opt.
 */
#define LTV_BENCH_TX_MAX_PACKETS 5u
#define LTV_BENCH_TX_MIN_INTERVAL_MS 2000u
#define LTV_BENCH_TX_MAX_INTERVAL_MS 60000u
#define LTV_BENCH_TX_PING_BYTES 4u
#define LTV_BENCH_TX_FRAME_BYTES (LTV_LINK_HEADER_BYTES + LTV_BENCH_TX_PING_BYTES)

typedef struct {
    uint16_t sender_id;
    uint8_t packet_count;
    uint32_t interval_ms;
    uint32_t estimated_airtime_us_per_packet;
    uint32_t estimated_airtime_us_total;
} ltv_bench_tx_plan_t;

/* Returns 0 for invalid frame length, otherwise estimated LoRa airtime in
 * microseconds at the fixed experimental RX profile, NOT a spectral or legal
 * EIRP/duty-cycle compliance check. */
uint32_t ltv_bench_lora_airtime_us(size_t frame_bytes);

/* Only local bench identities 1 or 2, bounded count and interval accepted. */
bool ltv_bench_tx_plan_make(uint16_t sender_id, uint8_t count,
                            uint32_t interval_ms, ltv_bench_tx_plan_t *plan);

/* Build a deterministic PING frame for display/host tests only. No SPI, PA,
 * GPIO, TX FIFO, or radio mode APIs are referenced by this component. */
bool ltv_bench_tx_frame(const ltv_bench_tx_plan_t *plan, uint8_t index,
                         uint8_t *out, size_t capacity, size_t *written);

#endif
