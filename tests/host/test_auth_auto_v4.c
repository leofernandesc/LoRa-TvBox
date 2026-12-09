#include "dtn_fsm_v4.h"
#include "mock_air.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {uint16_t id;unsigned seq;uint8_t root;unsigned lookups;} cred_t;
static bool keyfn(void *ctx,uint16_t peer,uint8_t k[32])
{
    cred_t *c=ctx;c->lookups++;
    if(peer!=3u-c->id)return false;
    memset(k,c->root,32);return true;
}
static bool entropy(void *ctx,uint8_t *p,size_t n)
{
    cred_t *c=ctx;if(n!=16)return false;
    memset(p,0,n);p[0]=(uint8_t)c->id;p[1]=(uint8_t)++c->seq;return true;
}
static ltv_mock_air_medium_t air;
static ltv_mock_radio_node_t mr[2];
static ltv_radio_hal_t radio[2];
static ltv_bundle_store_t store[2];
static ltv_v4_node_t node[2];
static ltv_v4_peers_t peers[2];
static cred_t cred[2];
static ltv_lora_modulation_t mod;
static void setup(void)
{
    ltv_board_config_t b;ltv_band_plan_t p;
    ltv_lora_make_board_config(LTV_BOARD_PRESET_HELTEC_V4,&b);
    ltv_lora_make_band_plan(b.band,false,&p);mod=p.discovery_mod;
    ltv_mock_air_init(&air,17);
    for(unsigned i=0;i<2;i++){
        uint16_t id=(uint16_t)(i+1),other=(uint16_t)(2-i);
        cred[i]=(cred_t){.id=id,.root=7};
        ltv_store_init(&store[i],id);
        assert(ltv_mock_radio_bind(&radio[i],&mr[i],&air,&b)==LTV_RADIO_OK);
        ltv_v4_node_cfg_t cfg={.node_id=id,.max_slots=2,.fixed_mod=mod,
            .key=keyfn,.entropy=entropy,.security_ctx=&cred[i]};
        assert(ltv_v4_node_init_auto(&node[i],&cfg,&radio[i],&store[i],&peers[i],&other,1,air.clock_us));
        assert(!node[i].cfg.peer_id && !ltv_v4_node_start(&node[i],air.clock_us));
    }
    assert(!air.total_transmissions);
    /* Independent reference values for this exact fixture:
     * seed = [node_id, 1, fourteen zero bytes], append BE16(node_id),
     * FNV-1a 32-bit then one xorshift32 step. Not a claim that random
     * jitter can never collide for arbitrary entropy. */
    assert(node[0].timing_rng==0x83f9ac57u && node[1].timing_rng==0x9910c3feu);
    assert(node[0].auto_next==air.clock_us+175665ull);
    assert(node[1].auto_next==air.clock_us+10230ull);
    assert(node[0].auto_next!=node[1].auto_next);
    for(unsigned i=0;i<2;i++)assert(node[i].auto_next<=LTV_V4_AUTO_JITTER_US &&
        node[i].airtime_credit_us==LTV_V4_AUTO_AIRTIME_CAP_US);
}
static void step(void)
{
    ltv_v4_node_tick(&node[0],air.clock_us);
    ltv_v4_node_tick(&node[1],air.clock_us);
    ltv_mock_air_advance_us(&air,10000);
}
static void inject_offer(uint16_t src,uint8_t root)
{
    uint8_t k[32],ni[16]={9},p[255];memset(k,root,32);
    ltv_v4_hs_t h={0};
    ltv_handshake_frame_t f={.pkt_type=LTV_PKT_HS_OFFER,.src_id=src,.dst_id=2,
        .session_id=1,.capabilities=LTV_CAP_FRAG_SUPPORT,.max_burst_packets=2,
        .negotiated_sf=mod.sf,.negotiated_bw_khz=mod.bw_khz,.negotiated_cr_denom=mod.cr_denom};
    size_t n=ltv_v4_hs_begin(&h,k,&f,ni,p,sizeof(p));assert(n);
    ltv_mock_radio_node_t *m=&mr[1];
    assert(m->rx_count<LTV_MOCK_AIR_QUEUE_DEPTH);
    size_t tail=(m->rx_head+m->rx_count)%LTV_MOCK_AIR_QUEUE_DEPTH;
    ltv_mock_air_frame_t *x=&m->rx_fifo[tail];memset(x,0,sizeof(*x));
    x->src_index=0;x->mod=mod;x->len=(uint8_t)n;memcpy(x->data,p,n);m->rx_count++;
    ltv_v4_hs_reset(&h);
    ltv_v4_node_tick(&node[1],air.clock_us);
}
void test_auth_auto_v4(void)
{
    setup();
    inject_offer(99,7);
    assert(!cred[1].lookups && cred[1].seq==1 && !peers[1].active_peer && !node[1].cfg.peer_id);
    inject_offer(1,9);
    assert(cred[1].lookups==1 && cred[1].seq==1 && node[1].security_errors==1 &&
        !peers[1].active_peer && !node[1].cfg.peer_id && !air.total_transmissions);
    uint8_t data[240];memset(data,0xab,sizeof(data));
    assert(ltv_store_enqueue_bundle(&store[0],LTV_PRIO_TELEMETRY_RECENT,1,data,sizeof(data),NULL));
    assert(ltv_store_enqueue_bundle(&store[1],LTV_PRIO_TELEMETRY_RECENT,1,data,16,NULL));
    for(unsigned i=0;i<2000 && (!node[0].completed_encounters || !node[1].completed_encounters);i++)step();
    for(unsigned i=0;i<2;i++){
        assert(node[i].completed_encounters==1 && node[i].sessions==1 && !node[i].timeouts);
        assert(node[i].state==LTV_V4_NODE_IDLE && !node[i].cfg.peer_id && !peers[i].active_peer);
        assert(ltv_v4_peers_get(&peers[i],(uint16_t)(2-i))->authenticated);
        assert(ltv_store_count_active(&store[i],NULL)==2 && !store[i].stats_gateway_purged);
    }
    uint64_t tx=air.total_transmissions;
    for(unsigned i=0;i<100;i++)step();
    assert(air.total_transmissions==tx);
    setup();cred[1].root=8;
    for(unsigned i=0;i<2000 && !ltv_v4_peers_get(&peers[0],2)->failures;i++)step();
    assert(ltv_v4_peers_get(&peers[0],2)->failures==1 && !peers[0].active_peer);
    assert(!node[0].sessions && !node[1].sessions && !node[0].completed_encounters &&
        !node[1].completed_encounters && !node[1].physical_tx && cred[1].seq==1);
    assert(!ltv_v4_peers_get(&peers[1],1)->authenticated);
    puts("[PASS] V4 automatic pair integration: verified inbound routing, directed polling, completion and wrong-key cooldown");

    /* Budget prevents new outgoing reservations until sufficient modeled
       airtime has accrued; forced credit only in this test fixture. */
    setup();node[0].airtime_credit_us=0;
    for(unsigned i=0;i<100;i++)step();
    assert(!air.total_transmissions && !peers[0].active_peer &&
        node[0].airtime_credit_us<=10000ull);
    /* An empty but valid authenticated encounter also completes. */
    for(unsigned i=0;i<6000 && (!node[0].completed_encounters || !node[1].completed_encounters);i++)step();
    assert(node[0].completed_encounters==1 && node[1].completed_encounters==1);
    assert(node[0].airtime_charged_us>0 && node[1].airtime_charged_us>0);
    assert(!store[0].stats_rx_unique && !store[1].stats_rx_unique);
    /* Exhaust the credit while an OFFER is queued; no TX on denial, and
       release the reservation with failure backoff. */
    setup();
    for(unsigned i=0;i<200 && !peers[0].active_peer;i++)step();
    assert(peers[0].active_peer==2 && !node[0].physical_tx);
    node[0].airtime_credit_us=0;
    for(unsigned i=0;i<100 && peers[0].active_peer;i++)step();
    assert(node[0].airtime_denied==1 && !node[0].physical_tx &&
        !peers[0].active_peer && !node[0].airtime_charged_us &&
        ltv_v4_peers_get(&peers[0],2)->failures==1);
    puts("[PASS] V4 automatic timing: startup jitter, airtime refill and denial, empty encounter");
}
