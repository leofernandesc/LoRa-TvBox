#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "bench_tx_plan.h"

int main(void)
{
    ltv_bench_tx_plan_t p = {0};
    assert(!ltv_bench_tx_plan_make(0, 3, 2000, &p));
    assert(!ltv_bench_tx_plan_make(3, 3, 2000, &p));
    assert(!ltv_bench_tx_plan_make(1, 0, 2000, &p));
    assert(!ltv_bench_tx_plan_make(1, 6, 2000, &p));
    assert(!ltv_bench_tx_plan_make(1, 1, 1999, &p));
    assert(!ltv_bench_tx_plan_make(1, 1, 60001, &p));
    assert(!ltv_bench_tx_plan_make(1, 1, 2000, NULL));
    assert(ltv_bench_lora_airtime_us(0) == 0);
    assert(ltv_bench_lora_airtime_us(10) == 0);
    assert(ltv_bench_lora_airtime_us(LTV_LINK_FRAME_MAX + 1) == 0);
    assert(ltv_bench_lora_airtime_us(11) == 41216);
    assert(ltv_bench_lora_airtime_us(15) == 46336);
    assert(ltv_bench_lora_airtime_us(43) == 87296);

    assert(ltv_bench_tx_plan_make(1, 3, 2000, &p));
    assert(p.packet_count == 3 && p.interval_ms == 2000);
    assert(p.estimated_airtime_us_per_packet == 46336);
    assert(p.estimated_airtime_us_total == 139008);
    uint8_t buf[LTV_LINK_FRAME_MAX] = {0};
    size_t written = 99;
    assert(!ltv_bench_tx_frame(&p, 0, buf, 14, &written) && written == 0);
    assert(ltv_bench_tx_frame(&p, 0, buf, sizeof(buf), &written));
    assert(written == 15);
    const uint8_t expected[] = {
        0x4c, 0x54, 0x01, 0x01, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x01, 0x04, 'P','I','N','G'
    };
    assert(memcmp(buf, expected, sizeof(expected)) == 0);
    ltv_link_packet_t decoded = {0};
    assert(ltv_link_packet_decode(buf, written, &decoded) == LTV_LINK_DECODE_OK);
    assert(decoded.sequence == 1 && decoded.sender_id == 1);
    assert(ltv_bench_tx_frame(&p, 2, buf, sizeof(buf), &written));
    assert(ltv_link_packet_decode(buf, written, &decoded) == LTV_LINK_DECODE_OK);
    assert(decoded.sequence == 3);
    assert(!ltv_bench_tx_frame(&p, 3, buf, sizeof(buf), &written));
    assert(!ltv_bench_tx_frame(&p, 0, NULL, sizeof(buf), &written));
    assert(!ltv_bench_tx_frame(&p, 0, buf, sizeof(buf), NULL));
    assert(!ltv_bench_tx_frame(NULL, 0, buf, sizeof(buf), &written));
    p.estimated_airtime_us_total = 1;
    assert(!ltv_bench_tx_frame(&p, 0, buf, sizeof(buf), &written));
    assert(written == 0);
    assert(ltv_bench_tx_plan_make(2, 5, 60000, &p));
    assert(p.estimated_airtime_us_total == 5 * 46336);
    assert(ltv_bench_tx_frame(&p, 4, buf, sizeof(buf), &written));
    assert(buf[4] == 0 && buf[5] == 2 && buf[9] == 5);
    puts("PASS: dry-run TX plan, ToA estimates, bounds and deterministic PING vectors");
    return 0;
}
