#ifndef LTV_BENCH_TX_FSM_H
#define LTV_BENCH_TX_FSM_H

#include <stdbool.h>
#include <stdint.h>
#include "bench_tx_plan.h"

#if defined(ESP_PLATFORM) && defined(LTV_BENCH_HOST_TX_SIM_ONLY)
#error "Host-only TX simulation must never be built into ESP-IDF firmware"
#endif

/* This is an offline event-driven controller, NOT a radio driver.
 * The firmware build has NO entrypoint to unlock it. Only a separately
 * compiled host simulation may advance it beyond LTV_TX_LOCKED.
 */
#define LTV_BENCH_TX_DONE_TIMEOUT_MS 500u

typedef enum {
    LTV_TX_LOCKED = 0,
    LTV_TX_READY,
    LTV_TX_WAIT_DONE,
    LTV_TX_GAP,
    LTV_TX_COMPLETE,
    LTV_TX_TIMEOUT,
    LTV_TX_ABORTED
} ltv_bench_tx_state_t;

typedef struct {
    ltv_bench_tx_plan_t plan;
    ltv_bench_tx_state_t state;
    uint8_t issued;
    uint8_t completed;
    uint32_t deadline_ms;
    uint32_t next_allowed_ms;
} ltv_bench_tx_fsm_t;

bool ltv_bench_tx_fsm_init(ltv_bench_tx_fsm_t *fsm,
                           const ltv_bench_tx_plan_t *plan);
ltv_bench_tx_state_t ltv_bench_tx_fsm_tick(ltv_bench_tx_fsm_t *fsm,
                                           uint32_t now_ms);
bool ltv_bench_tx_fsm_on_done(ltv_bench_tx_fsm_t *fsm, uint32_t now_ms);
bool ltv_bench_tx_fsm_abort(ltv_bench_tx_fsm_t *fsm);

/* This opt-in symbol is NEVER defined by the embedded build.
 * It is restricted to native host tests with simulated TxDone events.
 */
#ifdef LTV_BENCH_HOST_TX_SIM_ONLY
bool ltv_bench_tx_fsm_sim_begin(ltv_bench_tx_fsm_t *fsm, uint32_t now_ms);
bool ltv_bench_tx_fsm_sim_issue(ltv_bench_tx_fsm_t *fsm, uint32_t now_ms);
#endif

#endif
