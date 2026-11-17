#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "bench_tx_fsm.h"

int main(void)
{
    ltv_bench_tx_plan_t plan = {0};
    assert(ltv_bench_tx_plan_make(1u, 3u, 2000u, &plan));
    ltv_bench_tx_fsm_t fsm = {0};
    assert(!ltv_bench_tx_fsm_init(NULL, &plan));
    assert(!ltv_bench_tx_fsm_init(&fsm, NULL));
    assert(fsm.state == LTV_TX_LOCKED);
    ltv_bench_tx_plan_t corrupted = plan;
    corrupted.estimated_airtime_us_total += 1u;
    assert(!ltv_bench_tx_fsm_init(&fsm, &corrupted));
    assert(fsm.state == LTV_TX_LOCKED);
    assert(ltv_bench_tx_fsm_init(&fsm, &plan));
    assert(ltv_bench_tx_fsm_tick(&fsm, 10000u) == LTV_TX_LOCKED);
    assert(!ltv_bench_tx_fsm_on_done(&fsm, 10000u));
    assert(!ltv_bench_tx_fsm_abort(&fsm));

    /* Only a host build with -DLTV_BENCH_HOST_TX_SIM_ONLY can begin. */
    assert(ltv_bench_tx_fsm_sim_begin(&fsm, 1000u));
    assert(!ltv_bench_tx_fsm_sim_begin(&fsm, 1000u));
    assert(ltv_bench_tx_fsm_sim_issue(&fsm, 1000u));
    assert(!ltv_bench_tx_fsm_sim_issue(&fsm, 1001u));
    assert(ltv_bench_tx_fsm_tick(&fsm, 1100u) == LTV_TX_WAIT_DONE);
    assert(ltv_bench_tx_fsm_on_done(&fsm, 1100u));
    assert(fsm.state == LTV_TX_GAP && fsm.issued == 1 && fsm.completed == 1);
    assert(!ltv_bench_tx_fsm_on_done(&fsm, 1101u));
    assert(!ltv_bench_tx_fsm_sim_issue(&fsm, 3099u));
    assert(ltv_bench_tx_fsm_tick(&fsm, 3099u) == LTV_TX_GAP);
    assert(ltv_bench_tx_fsm_tick(&fsm, 3100u) == LTV_TX_READY);
    assert(ltv_bench_tx_fsm_sim_issue(&fsm, 3100u));
    assert(ltv_bench_tx_fsm_on_done(&fsm, 3200u));
    assert(fsm.issued == 2 && fsm.completed == 2);
    assert(ltv_bench_tx_fsm_tick(&fsm, 5199u) == LTV_TX_GAP);
    assert(ltv_bench_tx_fsm_tick(&fsm, 5200u) == LTV_TX_READY);
    assert(ltv_bench_tx_fsm_sim_issue(&fsm, 5200u));
    assert(ltv_bench_tx_fsm_on_done(&fsm, 5300u));
    assert(fsm.state == LTV_TX_COMPLETE && fsm.issued == 3 && fsm.completed == 3);
    assert(!ltv_bench_tx_fsm_sim_issue(&fsm, 5301u));
    assert(!ltv_bench_tx_fsm_abort(&fsm));

    assert(ltv_bench_tx_fsm_init(&fsm, &plan));
    assert(ltv_bench_tx_fsm_sim_begin(&fsm, 0u));
    assert(ltv_bench_tx_fsm_sim_issue(&fsm, 0u));
    assert(ltv_bench_tx_fsm_tick(&fsm, 499u) == LTV_TX_WAIT_DONE);
    assert(ltv_bench_tx_fsm_tick(&fsm, 500u) == LTV_TX_TIMEOUT);
    assert(!ltv_bench_tx_fsm_on_done(&fsm, 501u));
    assert(!ltv_bench_tx_fsm_sim_issue(&fsm, 501u));
    assert(fsm.issued == 1 && fsm.completed == 0);

    assert(ltv_bench_tx_fsm_init(&fsm, &plan));
    assert(ltv_bench_tx_fsm_sim_begin(&fsm, 100u));
    assert(ltv_bench_tx_fsm_sim_issue(&fsm, 100u));
    assert(!ltv_bench_tx_fsm_on_done(&fsm, 600u));
    assert(fsm.state == LTV_TX_TIMEOUT);

    assert(ltv_bench_tx_fsm_init(&fsm, &plan));
    assert(ltv_bench_tx_fsm_sim_begin(&fsm, 0u));
    assert(ltv_bench_tx_fsm_sim_issue(&fsm, 0u));
    assert(ltv_bench_tx_fsm_abort(&fsm));
    assert(fsm.state == LTV_TX_ABORTED);
    assert(!ltv_bench_tx_fsm_sim_issue(&fsm, 1000u));

    /* Wrap-around of the 32-bit milliseconds counter must be safe. */
    assert(ltv_bench_tx_fsm_init(&fsm, &plan));
    assert(ltv_bench_tx_fsm_sim_begin(&fsm, UINT32_MAX - 99u));
    assert(ltv_bench_tx_fsm_sim_issue(&fsm, UINT32_MAX - 99u));
    assert(ltv_bench_tx_fsm_tick(&fsm, 50u) == LTV_TX_WAIT_DONE);
    assert(ltv_bench_tx_fsm_tick(&fsm, 400u) == LTV_TX_TIMEOUT);

    assert(ltv_bench_tx_fsm_tick(NULL, 100u) == LTV_TX_ABORTED);
    assert(!ltv_bench_tx_fsm_on_done(NULL, 100u));
    assert(!ltv_bench_tx_fsm_abort(NULL));
    puts("PASS: host-sim TX FSM lock, spacing, TxDone, timeout, abort, wrap, no retry");
    return 0;
}
