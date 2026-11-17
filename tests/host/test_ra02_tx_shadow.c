#include <assert.h>
#include <stdio.h>

#include "ra02_tx_shadow.h"

static void nominal(void)
{
    ra02_tx_shadow_t radio = {0};
    ltv_radio_port_t port = ra02_tx_shadow_port(&radio);
    ltv_bench_tx_plan_t plan = {0};
    ltv_sim_link_t link = {0};
    ltv_radio_event_t done = {0};
    assert(ltv_bench_tx_plan_make(1u, 1u, 2000u, &plan));
    assert(ltv_sim_link_init(&link, port, &plan, 2u));
    assert(radio.op_mode == RA02_SHADOW_LORA_STANDBY);
    assert(ltv_sim_link_begin(&link, 0u));
    /* Stale TxDone cannot complete a not-yet-issued transmission. */
    radio.irq_flags = RA02_SHADOW_TX_DONE;
    assert(ra02_tx_shadow_on_irq(&radio, RA02_SHADOW_TX_DONE, &done) == LTV_RADIO_INVALID);
    assert(ltv_sim_link_step(&link, 0u) == LTV_RADIO_OK);
    assert(radio.pending && radio.sent == 1u && radio.length == 15u);
    assert(radio.op_mode == RA02_SHADOW_LORA_TX);
    assert((radio.dio_mapping1 & 0xc0u) == RA02_SHADOW_DIO0_TX_DONE);
    assert((radio.irq_flags & RA02_SHADOW_TX_DONE) == 0u);
    assert(ra02_tx_shadow_on_irq(&radio, 0u, &done) == LTV_RADIO_BUSY);
    assert(ra02_tx_shadow_on_irq(&radio, RA02_SHADOW_TX_DONE, &done) == LTV_RADIO_OK);
    assert(done.simulated && done.kind == LTV_EVENT_DONE);
    assert(radio.op_mode == RA02_SHADOW_LORA_STANDBY);
    assert((radio.dio_mapping1 & 0xc0u) == RA02_SHADOW_DIO0_RX_DONE);
    assert(ltv_sim_link_event(&link, &done, 50u));
    assert(link.tx.state == LTV_TX_COMPLETE && link.tx.completed == 1u);
    assert(radio.completed == 1u && radio.safe_calls == 1u);
    assert(ra02_tx_shadow_on_irq(&radio, RA02_SHADOW_TX_DONE, &done) == LTV_RADIO_INVALID);
}

static void failure_paths(void)
{
    ra02_tx_shadow_t r = {0};
    ltv_radio_port_t port = ra02_tx_shadow_port(&r);
    ltv_bench_tx_plan_t plan = {0};
    ltv_sim_link_t link = {0};
    ltv_radio_event_t event = {0};
    assert(ltv_bench_tx_plan_make(1u, 1u, 2000u, &plan));
    assert(port.command(port.context, LTV_RADIO_SEND, NULL, 0u) == LTV_RADIO_INVALID);
    assert(port.command(port.context, LTV_RADIO_INIT, NULL, 0u) == LTV_RADIO_OK);
    assert(port.command(port.context, LTV_RADIO_SEND, NULL, 0u) == LTV_RADIO_INVALID);
    assert(port.command(port.context, LTV_RADIO_PREPARE, NULL, 15u) == LTV_RADIO_INVALID);
    assert(port.command(port.context, LTV_RADIO_PREPARE, r.fifo, 44u) == LTV_RADIO_INVALID);

    /* FIFO staging failure aborts before any modeled mode transition. */
    r.fail_stage = true;
    assert(ltv_sim_link_init(&link, port, &plan, 2u));
    assert(ltv_sim_link_begin(&link, 0u));
    assert(ltv_sim_link_step(&link, 0u) == LTV_RADIO_IO);
    assert(link.tx.state == LTV_TX_ABORTED && r.sent == 0u);
    assert(r.op_mode == RA02_SHADOW_LORA_STANDBY);
    r.fail_stage = false;

    /* Timeout must request SAFE; it must never auto-retry. */
    assert(ltv_sim_link_init(&link, port, &plan, 2u));
    assert(ltv_sim_link_begin(&link, 10u));
    assert(ltv_sim_link_step(&link, 10u) == LTV_RADIO_OK);
    assert(ltv_sim_link_step(&link, 510u) == LTV_RADIO_OK);
    assert(link.tx.state == LTV_TX_TIMEOUT && r.sent == 1u);
    assert(!r.pending && r.op_mode == RA02_SHADOW_LORA_STANDBY);
    assert(ltv_sim_link_step(&link, 10000u) == LTV_RADIO_OK && r.sent == 1u);

    /* Failed standby confirmation leaves explicit unsafe modeled state. */
    r.fail_safe = true;
    assert(ltv_sim_link_init(&link, port, &plan, 2u));
    assert(ltv_sim_link_begin(&link, 0u));
    assert(ltv_sim_link_step(&link, 0u) == LTV_RADIO_OK);
    assert(ltv_sim_link_abort(&link) == LTV_RADIO_IO);
    assert(r.pending && r.op_mode == RA02_SHADOW_LORA_TX);
    assert(port.command(port.context, LTV_RADIO_INIT, NULL, 0u) == LTV_RADIO_BUSY);
    assert(ra02_tx_shadow_on_irq(&r, 0u, &event) == LTV_RADIO_BUSY);
    r.fail_safe = false;
    assert(port.command(port.context, LTV_RADIO_SAFE, NULL, 0u) == LTV_RADIO_OK);
    assert(!r.pending && r.op_mode == RA02_SHADOW_LORA_STANDBY);

    /* Simulate TxDone arriving while standby verification is broken. */
    assert(ltv_sim_link_init(&link, port, &plan, 2u));
    assert(ltv_sim_link_begin(&link, 0u));
    assert(ltv_sim_link_step(&link, 0u) == LTV_RADIO_OK);
    r.fail_irq_standby = true;
    assert(ra02_tx_shadow_on_irq(&r, RA02_SHADOW_TX_DONE, &event) == LTV_RADIO_IO);
    assert(r.pending && r.completed == 0u);
    r.fail_irq_standby = false;
    assert(port.command(port.context, LTV_RADIO_SAFE, NULL, 0u) == LTV_RADIO_OK);
}

int main(void)
{
    nominal();
    failure_paths();
    puts("PASS: host-only SX1278 TX shadow, IRQ/standby/failures (SIMULATED, NO RF)");
    return 0;
}
