#include "bench_tx_fsm.h"

#include <string.h>

static bool time_reached(uint32_t now, uint32_t deadline)
{
    /* All intervals in this FSM are << INT32_MAX milliseconds. */
    return (uint32_t)(now - deadline) < 0x80000000u;
}

bool ltv_bench_tx_fsm_init(ltv_bench_tx_fsm_t *fsm,
                           const ltv_bench_tx_plan_t *plan)
{
    if (fsm == NULL) return false;
    memset(fsm, 0, sizeof(*fsm));
    fsm->state = LTV_TX_LOCKED;
    if (plan == NULL) return false;
    ltv_bench_tx_plan_t validated = {0};
    if (!ltv_bench_tx_plan_make(plan->sender_id, plan->packet_count,
                                plan->interval_ms, &validated)) return false;
    if (plan->sender_id != validated.sender_id ||
        plan->packet_count != validated.packet_count ||
        plan->interval_ms != validated.interval_ms ||
        plan->estimated_airtime_us_per_packet != validated.estimated_airtime_us_per_packet ||
        plan->estimated_airtime_us_total != validated.estimated_airtime_us_total) return false;
    fsm->plan = validated;
    return true;
}

ltv_bench_tx_state_t ltv_bench_tx_fsm_tick(ltv_bench_tx_fsm_t *fsm,
                                           uint32_t now_ms)
{
    if (fsm == NULL) return LTV_TX_ABORTED;
    if (fsm->state == LTV_TX_WAIT_DONE &&
        time_reached(now_ms, fsm->deadline_ms)) {
        fsm->state = LTV_TX_TIMEOUT;  /* No automatic retry. */
    } else if (fsm->state == LTV_TX_GAP &&
               time_reached(now_ms, fsm->next_allowed_ms)) {
        fsm->state = LTV_TX_READY;   /* Ready != transmitted. */
    }
    return fsm->state;
}

bool ltv_bench_tx_fsm_on_done(ltv_bench_tx_fsm_t *fsm, uint32_t now_ms)
{
    if (fsm == NULL || fsm->state != LTV_TX_WAIT_DONE) return false;
    if (time_reached(now_ms, fsm->deadline_ms)) {
        fsm->state = LTV_TX_TIMEOUT;
        return false;
    }
    if (fsm->issued != (uint8_t)(fsm->completed + 1u) ||
        fsm->issued > fsm->plan.packet_count) {
        fsm->state = LTV_TX_ABORTED;
        return false;
    }
    ++fsm->completed;
    if (fsm->completed == fsm->plan.packet_count) {
        fsm->state = LTV_TX_COMPLETE;
    } else {
        fsm->next_allowed_ms = now_ms + fsm->plan.interval_ms;
        fsm->state = LTV_TX_GAP;
    }
    return true;
}

bool ltv_bench_tx_fsm_abort(ltv_bench_tx_fsm_t *fsm)
{
    if (fsm == NULL || fsm->state == LTV_TX_LOCKED ||
        fsm->state == LTV_TX_COMPLETE ||
        fsm->state == LTV_TX_ABORTED) return false;
    fsm->state = LTV_TX_ABORTED;
    return true;
}

#ifdef LTV_BENCH_HOST_TX_SIM_ONLY
bool ltv_bench_tx_fsm_sim_begin(ltv_bench_tx_fsm_t *fsm, uint32_t now_ms)
{
    if (fsm == NULL || fsm->state != LTV_TX_LOCKED ||
        fsm->plan.packet_count == 0u) return false;
    fsm->next_allowed_ms = now_ms;
    fsm->state = LTV_TX_READY;
    return true;
}

bool ltv_bench_tx_fsm_sim_issue(ltv_bench_tx_fsm_t *fsm, uint32_t now_ms)
{
    if (fsm == NULL || fsm->state != LTV_TX_READY ||
        fsm->issued >= fsm->plan.packet_count ||
        !time_reached(now_ms, fsm->next_allowed_ms)) return false;
    ++fsm->issued;
    fsm->deadline_ms = now_ms + LTV_BENCH_TX_DONE_TIMEOUT_MS;
    fsm->state = LTV_TX_WAIT_DONE;
    return true;
}
#endif
