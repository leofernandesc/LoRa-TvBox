#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "link_transport.h"

typedef struct { ltv_sim_radio_t a,b; ltv_sim_link_t tx,rx; } pair_t;
static pair_t pair;
static void reset(unsigned sender)
{
    memset(&pair,0,sizeof(pair)); ltv_bench_tx_plan_t p;
    assert(ltv_bench_tx_plan_make((uint16_t)sender,3,2000,&p));
    assert(ltv_sim_link_init(&pair.tx,ltv_sim_radio_port(&pair.a),&p,(uint16_t)(3-sender)));
    assert(ltv_bench_tx_plan_make((uint16_t)(3-sender),3,2000,&p));
    assert(ltv_sim_link_init(&pair.rx,ltv_sim_radio_port(&pair.b),&p,(uint16_t)sender));
}
static ltv_radio_event_t send_at(uint32_t now)
{
    assert(ltv_sim_link_step(&pair.tx,now)==LTV_RADIO_OK);
    assert(pair.a.pending);
    ltv_radio_event_t rx;
    assert(ltv_sim_radio_complete(&pair.a,&rx)==LTV_RADIO_OK);
    ltv_radio_event_t done={.kind=LTV_EVENT_DONE,.simulated=true};
    assert(ltv_sim_link_event(&pair.tx,&done,now+47));
    return rx;
}
static void report(const char *label)
{
    printf("SIMULATED %s planned=%u sent=%u delivered=%u valid=%u duplicate_or_old=%u "
           "CRC=%u malformed=%u missing=%u timeout=%u abort=%u backend_errors=%u "
           "delivery_ratio=%u/%u (valid/sent; 0 denominator undefined)\n",label,
           pair.tx.tx.plan.packet_count,pair.a.sent,pair.rx.delivered,
           pair.rx.rx.accepted,pair.rx.rx.duplicate_or_old,pair.rx.crc_errors,
           pair.rx.malformed,pair.rx.rx.skipped_sequences,pair.tx.timeouts,
           pair.tx.aborts,pair.tx.backend_errors,pair.rx.rx.accepted,pair.a.sent);
}
static void nominal(unsigned sender)
{
    reset(sender); assert(ltv_sim_link_begin(&pair.tx,0));
    for (unsigned i=0;i<3;++i) {
        ltv_radio_event_t e=send_at(i*2047);
        ltv_link_packet_t decoded;
        assert(e.simulated && e.length==15);
        assert(ltv_link_packet_decode(e.bytes,e.length,&decoded)==LTV_LINK_DECODE_OK);
        assert(decoded.sender_id==sender && decoded.sequence==i+1);
        assert(decoded.payload_len==4 && memcmp(decoded.payload,"PING",4)==0);
        assert(ltv_sim_link_event(&pair.rx,&e,i*2047+47));
        if (i<2) {
            assert(ltv_sim_link_step(&pair.tx,i*2047+2046)==LTV_RADIO_OK);
            assert(pair.a.sent==i+1); /* gap measured AFTER TxDone */
        }
    }
    assert(pair.tx.tx.state==LTV_TX_COMPLETE && pair.tx.tx.completed==3);
    assert(ltv_sim_link_step(&pair.tx,10000)==LTV_RADIO_OK && pair.a.sent==3);
    assert(!ltv_sim_link_begin(&pair.tx,10000));
    assert(pair.rx.rx.accepted==3 && pair.rx.rx.skipped_sequences==0);
    report(sender==1?"A->B":"B->A");
}
int main(void)
{
    nominal(1); nominal(2);
    reset(1); assert(ltv_sim_link_begin(&pair.tx,0));
    ltv_radio_event_t e1=send_at(0), e2=send_at(2047), e3=send_at(4094);
    assert(ltv_sim_link_event(&pair.rx,&e1,47));
    /* Drop seq2, deliver seq3, duplicate seq3, then out-of-order seq2. */
    assert(ltv_sim_link_event(&pair.rx,&e3,4141));
    assert(!ltv_sim_link_event(&pair.rx,&e3,4142));
    assert(!ltv_sim_link_event(&pair.rx,&e2,4143));
    assert(pair.rx.rx.accepted==2 && pair.rx.rx.duplicate_or_old==2);
    assert(pair.rx.rx.skipped_sequences==1); /* historical gap, not final loss */
    report("loss/duplicate/reorder");

    reset(1); assert(ltv_sim_link_begin(&pair.tx,0)); e1=send_at(0);
    e2=e1; e2.crc_ok=false;
    assert(!ltv_sim_link_event(&pair.rx,&e2,50) && pair.rx.crc_errors==1);
    e2=e1; e2.length=14;
    assert(!ltv_sim_link_event(&pair.rx,&e2,50));
    e2=e1; e2.length=LTV_LINK_FRAME_MAX+1;
    assert(!ltv_sim_link_event(&pair.rx,&e2,50));
    e2=e1; e2.bytes[2]=99;
    assert(!ltv_sim_link_event(&pair.rx,&e2,50));
    e2=e1; e2.bytes[5]=2;
    assert(!ltv_sim_link_event(&pair.rx,&e2,50) && pair.rx.unexpected_peer==1);
    assert(pair.rx.malformed==3 && pair.rx.rx.accepted==0);
    assert(ltv_sim_link_event(&pair.rx,&e1,51)); /* rejected frames don't poison tracker */
    report("CRC/truncated/oversize/version/peer");

    reset(1); ltv_radio_event_t done={.kind=LTV_EVENT_DONE,.simulated=true};
    assert(!ltv_sim_link_event(&pair.tx,&done,0)); /* locked */
    assert(ltv_sim_link_step(&pair.tx,0)==LTV_RADIO_OK && pair.a.sent==0);
    assert(ltv_sim_link_begin(&pair.tx,0));
    assert(ltv_sim_link_step(&pair.tx,0)==LTV_RADIO_OK);
    assert(ltv_sim_link_step(&pair.tx,499)==LTV_RADIO_OK);
    assert(ltv_sim_link_step(&pair.tx,500)==LTV_RADIO_OK);
    assert(pair.tx.tx.state==LTV_TX_TIMEOUT && pair.tx.timeouts==1 && !pair.a.pending);
    assert(!ltv_sim_link_event(&pair.tx,&done,501));
    assert(!ltv_sim_link_event(&pair.tx,&done,502));
    assert(pair.tx.timeouts==1);
    assert(ltv_sim_link_step(&pair.tx,9999)==LTV_RADIO_OK && pair.a.sent==1);
    report("missing-TxDone/deadline/no-retry");

    reset(1); assert(ltv_sim_link_begin(&pair.tx,0));
    assert(ltv_sim_link_step(&pair.tx,0)==LTV_RADIO_OK);
    assert(ltv_sim_link_abort(&pair.tx)==LTV_RADIO_OK);
    assert(ltv_sim_link_abort(&pair.tx)==LTV_RADIO_OK);
    assert(pair.tx.tx.state==LTV_TX_ABORTED && pair.tx.aborts==1 && !pair.a.pending);
    assert(!ltv_sim_link_event(&pair.tx,&done,47));
    assert(!ltv_sim_link_begin(&pair.tx,2000));
    assert(ltv_sim_link_step(&pair.tx,2000)==LTV_RADIO_OK && pair.a.sent==1);
    report("abort-pending");

    reset(1); pair.a.fail_send=true; assert(ltv_sim_link_begin(&pair.tx,0));
    assert(ltv_sim_link_step(&pair.tx,0)==LTV_RADIO_IO);
    assert(pair.tx.backend_errors==1 && pair.tx.tx.state==LTV_TX_ABORTED);
    assert(pair.a.sent==0 && pair.tx.tx.issued==0); report("send-failure");
    reset(1); pair.a.fail_safe=true;
    assert(ltv_sim_link_abort(&pair.tx)==LTV_RADIO_IO && pair.tx.backend_errors==1);

    ltv_bench_tx_plan_t p; assert(ltv_bench_tx_plan_make(1,3,2000,&p));
    memset(&pair,0,sizeof(pair)); pair.a.fail_init=true;
    assert(!ltv_sim_link_init(&pair.tx,ltv_sim_radio_port(&pair.a),&p,2));
    assert(!ltv_sim_link_begin(&pair.tx,0) && pair.tx.backend_errors==1);
    assert(pair.tx.tx.state==LTV_TX_LOCKED); report("init-failure");
    reset(1); pair.tx.port.host_simulation=false;
    assert(!ltv_sim_link_begin(&pair.tx,0) && pair.a.sent==0);
    assert(ltv_sim_link_abort(&pair.tx)==LTV_RADIO_OK);
    assert(!ltv_sim_link_begin(&pair.tx,0)); /* abort while locked terminal */
    ltv_radio_port_t restricted={NULL,true,ltv_radio_tx_unavailable};
    assert(!ltv_sim_link_init(&pair.tx,restricted,&p,2)); /* flag alone cannot arm */
    assert(!ltv_sim_link_begin(&pair.tx,0));

    nominal(1); reset(1); /* explicit experimental reset, not persistent DTN */
    assert(pair.tx.tx.state==LTV_TX_LOCKED && pair.rx.rx.accepted==0);
    assert(!pair.rx.rx.has_sequence && pair.a.sent==0);
    assert(ltv_sim_link_begin(&pair.tx,0)); e1=send_at(0);
    assert(ltv_sim_link_event(&pair.rx,&e1,47) && pair.rx.rx.last_sequence==1);
    puts("PASS: deterministic bidirectional link and fault scenarios (SIMULATED, NO RF)");
}
