#include <assert.h>
#include <stdio.h>
#include "link_transport.h"
int main(void)
{
    ltv_bench_tx_plan_t plan;
    assert(ltv_bench_tx_plan_make(1,3,2000,&plan));
    ltv_sim_radio_t a={0}, b={0}; ltv_sim_link_t tx,rx;
    assert(ltv_sim_link_init(&tx,ltv_sim_radio_port(&a),&plan,2));
    assert(ltv_bench_tx_plan_make(2,3,2000,&plan));
    assert(ltv_sim_link_init(&rx,ltv_sim_radio_port(&b),&plan,1));
    assert(ltv_sim_link_step(&tx,0)==LTV_RADIO_OK && a.sent==0);
    assert(ltv_sim_link_begin(&tx,0));
    assert(ltv_sim_link_step(&tx,0)==LTV_RADIO_OK && a.sent==1);
    ltv_radio_event_t received;
    assert(ltv_sim_radio_complete(&a,&received)==LTV_RADIO_OK);
    assert(received.length==15);
    ltv_radio_event_t done={.kind=LTV_EVENT_DONE,.simulated=true};
    assert(ltv_sim_link_event(&tx,&done,47));
    assert(ltv_sim_link_event(&rx,&received,47));
    assert(rx.rx.accepted==1 && rx.rx.last_sequence==1);
    assert(ltv_sim_link_abort(&tx)==LTV_RADIO_OK);
    assert(ltv_sim_link_abort(&tx)==LTV_RADIO_OK && tx.aborts==1);
    assert(ltv_radio_tx_unavailable(NULL,LTV_RADIO_SEND,NULL,0)==LTV_RADIO_UNSUPPORTED);
    puts("PASS: simulated radio port, real codec/FSM and fail-closed production policy");
}
