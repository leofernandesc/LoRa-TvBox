#include "bench_tx_plan.h"

#include <string.h>

/* LoRa symbol duration = (2^7 / 125000) s = 1024 us.
 * Payload symbols: 8 + max(ceil((8*PL - 4*SF + 28 + 16*CRC - 20*IH)
 *                              / (4*(SF-2*DE))) * (CR+4), 0).
 * Fixed SF=7, CRC=1, IH=0, DE=0, CR=1, preamble=8.
 * Preamble = (8 + 4.25)*1024 = 12544 us.
 */
uint32_t ltv_bench_lora_airtime_us(size_t frame_bytes)
{
    if (frame_bytes < LTV_LINK_HEADER_BYTES || frame_bytes > LTV_LINK_FRAME_MAX) {
        return 0u;
    }
    const uint32_t numerator = 8u * (uint32_t)frame_bytes + 16u;
    const uint32_t denominator = 28u;
    const uint32_t blocks = (numerator + denominator - 1u) / denominator;
    const uint32_t payload_symbols = 8u + 5u * blocks;
    return 12544u + 1024u * payload_symbols;
}

bool ltv_bench_tx_plan_make(uint16_t sender_id, uint8_t count,
                            uint32_t interval_ms, ltv_bench_tx_plan_t *plan)
{
    if (plan == NULL) return false;
    memset(plan, 0, sizeof(*plan));
    if ((sender_id != 1u && sender_id != 2u) || count == 0u ||
        count > LTV_BENCH_TX_MAX_PACKETS ||
        interval_ms < LTV_BENCH_TX_MIN_INTERVAL_MS ||
        interval_ms > LTV_BENCH_TX_MAX_INTERVAL_MS) {
        return false;
    }
    const uint32_t airtime_us = ltv_bench_lora_airtime_us(LTV_BENCH_TX_FRAME_BYTES);
    if (airtime_us == 0u) return false;
    *plan = (ltv_bench_tx_plan_t) {
        .sender_id = sender_id,
        .packet_count = count,
        .interval_ms = interval_ms,
        .estimated_airtime_us_per_packet = airtime_us,
        .estimated_airtime_us_total = airtime_us * count
    };
    return true;
}

bool ltv_bench_tx_frame(const ltv_bench_tx_plan_t *plan, uint8_t index,
                         uint8_t *out, size_t capacity, size_t *written)
{
    if (written != NULL) *written = 0u;
    if (plan == NULL || written == NULL || out == NULL) return false;
    ltv_bench_tx_plan_t expected = {0};
    if (!ltv_bench_tx_plan_make(plan->sender_id, plan->packet_count,
                                plan->interval_ms, &expected) ||
        plan->sender_id != expected.sender_id ||
        plan->packet_count != expected.packet_count ||
        plan->interval_ms != expected.interval_ms ||
        plan->estimated_airtime_us_per_packet != expected.estimated_airtime_us_per_packet ||
        plan->estimated_airtime_us_total != expected.estimated_airtime_us_total ||
        index >= plan->packet_count) {
        return false;
    }
    const ltv_link_packet_t packet = {
        .type = LTV_LINK_TYPE_PING,
        .sender_id = plan->sender_id,
        .sequence = (uint32_t)index + 1u,
        .payload_len = LTV_BENCH_TX_PING_BYTES,
        .payload = {'P', 'I', 'N', 'G'}
    };
    return ltv_link_packet_encode(&packet, out, capacity, written);
}
