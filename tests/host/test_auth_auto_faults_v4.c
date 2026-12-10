#include "dtn_fsm_v4.h"
#include "mock_air.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do{if(!(c)){fprintf(stderr,"[FAIL] V4 automatic faults %d: %s (t=%llu us)\n",__LINE__,#c,(unsigned long long)air.clock_us);exit(1);}}while(0)
typedef struct {uint16_t id;uint32_t seq;} cred_t;
typedef struct {uint8_t p[255],len;} captured_t;
static ltv_mock_air_medium_t air;
static ltv_mock_radio_node_t mr[2];
static ltv_radio_hal_t radio[2];
static ltv_v4_node_t node[2];
static ltv_v4_peers_t peers[2];
static ltv_bundle_store_t store[2];
static cred_t cred[2];
static ltv_lora_modulation_t mod;
static uint8_t payload[240];
static captured_t offer,confirm,piece;
static unsigned drop_terminal,dropped;
static bool capture;
static ltv_radio_status_t (*base_tx)(ltv_radio_hal_t *,const uint8_t *,uint8_t,uint32_t);

static bool keyfn(void *ctx,uint16_t peer,uint8_t k[32])
{
    cred_t *c=ctx;if(peer!=3u-c->id)return false;
    memset(k,0x5a,32);return true;
}
/* Test-only fresh nonces even after simulated FSM reboot, same short SID. */
static bool entropy(void *ctx,uint8_t *p,size_t n)
{
    cred_t *c=ctx;if(n!=16)return false;
    uint32_t s=++c->seq;memset(p,0,n);
    p[0]=(uint8_t)c->id;p[1]=0x5a;
    p[12]=(uint8_t)(s>>24);p[13]=(uint8_t)(s>>16);
    p[14]=(uint8_t)(s>>8);p[15]=(uint8_t)s;return true;
}
static ltv_radio_status_t tx(ltv_radio_hal_t *r,const uint8_t *p,uint8_t len,uint32_t timeout)
{
    unsigned src=((ltv_mock_radio_node_t *)r->impl)->node_index,dst=1u-src;
    CHECK(src<2u && len>=2u && (p[1]>>4)==LTV_DTN_V4_VERSION);
    unsigned type=p[1]&15u;
    if(capture && src==0){
        captured_t *c=type==LTV_PKT_HS_OFFER?&offer:
            type==LTV_V4_PKT_CONFIRM?&confirm:
            type==LTV_V4_PKT_DATA_PIECE?&piece:NULL;
        if(c && !c->len){c->len=len;memcpy(c->p,p,len);}
    }
    bool hit=drop_terminal && src==1u && type==LTV_PKT_SACK &&
        len==41u && (p[7]&LTV_SACK_FLAG_SESSION_COMPLETE);
    uint16_t old=air.loss_permille[src][dst];
    if(hit){air.loss_permille[src][dst]=1000;drop_terminal--;dropped++;}
    ltv_radio_status_t st=base_tx(r,p,len,timeout);
    if(hit)air.loss_permille[src][dst]=old;
    return st;
}
static void init_node(unsigned i)
{
    uint16_t other=(uint16_t)(2u-i);
    ltv_v4_node_cfg_t cfg={.node_id=(uint16_t)(i+1u),.role=LTV_ROLE_BOAT_MOBILE,.max_slots=2,
        .fixed_mod=mod,.key=keyfn,.entropy=entropy,.security_ctx=&cred[i]};
    CHECK(ltv_v4_node_init_auto(&node[i],&cfg,&radio[i],&store[i],&peers[i],&other,1,air.clock_us));
}
static void setup(void)
{
    ltv_board_config_t b;ltv_band_plan_t p;
    ltv_lora_make_board_config(LTV_BOARD_PRESET_HELTEC_V4,&b);
    ltv_lora_make_band_plan(b.band,false,&p);mod=p.discovery_mod;
    ltv_mock_air_init(&air,81);
    offer.len=confirm.len=piece.len=0;drop_terminal=dropped=0;capture=true;
    for(unsigned i=0;i<2;i++){
        cred[i]=(cred_t){.id=(uint16_t)(i+1u)};
        ltv_store_init(&store[i],cred[i].id);
        CHECK(ltv_mock_radio_bind(&radio[i],&mr[i],&air,&b)==LTV_RADIO_OK);
        base_tx=radio[i].transmit;radio[i].transmit=tx;
        init_node(i);
    }
    for(unsigned i=0;i<sizeof(payload);i++)payload[i]=(uint8_t)(i*17u+3u);
    CHECK(ltv_store_enqueue_bundle(&store[0],LTV_PRIO_TELEMETRY_RECENT,1,payload,sizeof(payload),NULL));
}
static void step(bool both)
{
    if(both)ltv_v4_node_tick(&node[0],air.clock_us);
    ltv_v4_node_tick(&node[1],air.clock_us);
    ltv_mock_air_advance_us(&air,10000u);
    for(unsigned i=0;i<2;i++){
        CHECK(node[i].state!=LTV_V4_NODE_FAULT);
        CHECK((node[i].state==LTV_V4_NODE_IDLE)==(peers[i].active_peer==0));
        CHECK(node[i].cfg.peer_id==peers[i].active_peer && !store[i].stats_gateway_purged);
    }
}
static bool idle(void)
{return !peers[0].active_peer && !peers[1].active_peer;}
static void exact(unsigned i)
{
    CHECK(ltv_store_count_active(&store[i],NULL)==1);
    for(size_t j=0;j<LTV_STORE_MAX_ITEMS;j++){
        const ltv_store_item_t *it=&store[i].items[j];if(!it->valid)continue;
        CHECK(it->origin_id==1 && it->bundle_seq==1 && !it->frag_idx && it->frag_total==1 &&
              it->payload_len==sizeof(payload) && !memcmp(it->payload,payload,sizeof(payload)));
    }
}
static void inject(const captured_t *c)
{
    CHECK(c->len);
    ltv_mock_radio_node_t *m=&mr[1];CHECK(m->rx_count<LTV_MOCK_AIR_QUEUE_DEPTH);
    size_t tail=(m->rx_head+m->rx_count)%LTV_MOCK_AIR_QUEUE_DEPTH;
    ltv_mock_air_frame_t *f=&m->rx_fifo[tail];memset(f,0,sizeof(*f));
    f->src_index=0;f->mod=mod;f->len=c->len;memcpy(f->data,c->p,c->len);m->rx_count++;
}
/* The old OFFER has a valid root MAC, but is not fresh proof of liveness.
 * Bound the response and ensure no session/data/history update. */
static void replay_campaign(void)
{
    const ltv_v4_peer_t *e=ltv_v4_peers_get(&peers[1],1);
    uint64_t prior=e->last_auth_us;
    bool known=e->authenticated;
    uint32_t sessions=node[1].sessions,completed=node[1].completed_encounters,
        tx0=node[1].physical_tx,unique=store[1].stats_rx_unique,errors=node[1].security_errors;
    uint32_t timeouts=node[1].timeouts,nonce0=cred[1].seq;
    uint64_t charge=node[1].airtime_charged_us;
    if(air.clock_us<e->next_due_us)ltv_mock_air_advance_us(&air,e->next_due_us-air.clock_us);
    inject(&offer);step(false);
    CHECK(node[1].state==LTV_V4_NODE_HANDSHAKE && peers[1].active_peer==1 &&
        node[1].hs.phase==LTV_V4_HS_WAIT_CONFIRM && cred[1].seq==nonce0+1);
    for(unsigned i=0;i<3;i++){inject(&confirm);inject(&piece);step(false);}
    CHECK(node[1].security_errors>errors && node[1].sessions==sessions &&
        node[1].hs.phase==LTV_V4_HS_WAIT_CONFIRM && !ltv_v4_hs_session(&node[1].hs));
    uint64_t limit=air.clock_us+20000000ull;
    while(air.clock_us<limit && peers[1].active_peer)step(false);
    CHECK(!peers[1].active_peer && node[1].state==LTV_V4_NODE_IDLE);
    CHECK(node[1].timeouts==timeouts+1 && node[1].physical_tx>tx0 &&
          node[1].physical_tx-tx0<=4 && node[1].airtime_charged_us>charge);
    CHECK(node[1].sessions==sessions && node[1].completed_encounters==completed &&
          store[1].stats_rx_unique==unique && !node[1].burst.hs &&
          node[1].hs.phase==LTV_V4_HS_IDLE);
    e=ltv_v4_peers_get(&peers[1],1);
    CHECK(e->authenticated==known && e->last_auth_us==prior && e->failures>0);
    /* Immediate repeat is suppressed by inbound cooldown. */
    uint32_t seq=cred[1].seq;uint32_t txcount=node[1].physical_tx;
    inject(&offer);step(false);
    CHECK(!peers[1].active_peer && cred[1].seq==seq && node[1].physical_tx==txcount);
}
void test_auth_auto_faults_v4(void)
{
    setup();drop_terminal=1;
    uint64_t limit=air.clock_us+30000000ull;
    while(air.clock_us<limit && !(dropped==1 && idle() && node[0].timeouts))step(true);
    CHECK(dropped==1 && idle() && node[0].timeouts==1 && node[0].sessions==1 &&
          node[1].sessions==1 && node[0].completed_encounters==0 &&
          node[1].completed_encounters==1);
    CHECK(ltv_v4_peers_get(&peers[0],2)->failures==1 &&
          !ltv_v4_peers_get(&peers[0],2)->authenticated &&
          ltv_v4_peers_get(&peers[1],1)->authenticated);
    exact(0);exact(1);
    uint32_t unique=store[1].stats_rx_unique;
    capture=false;
    limit=air.clock_us+120000000ull;
    while(air.clock_us<limit && !(idle() && node[0].completed_encounters==1 &&
          node[1].completed_encounters==2))step(true);
    CHECK(idle() && node[0].completed_encounters==1 && node[1].completed_encounters==2 &&
          node[0].sessions==2 && node[1].sessions==2 && store[1].stats_rx_unique==unique);
    CHECK(!ltv_v4_peers_get(&peers[0],2)->failures &&
          ltv_v4_peers_get(&peers[0],2)->authenticated);
    exact(0);exact(1);
    puts("[PASS] V4 automatic fault recovery: lost terminal SACK, asymmetric cooldown, retained identity");

    CHECK(offer.len && confirm.len==40 && piece.len==255);
    replay_campaign();exact(1);
    /* Reboot responder FSM/scheduler with empty volatile store, preserved
       test entropy sequence. Old OFFER may elicit a bounded challenge but
       old CONFIRM/DATA cannot authenticate or populate the empty store. */
    ltv_store_init(&store[1],2);init_node(1);
    CHECK(!ltv_v4_peers_get(&peers[1],1)->authenticated);
    replay_campaign();
    CHECK(!ltv_store_count_active(&store[1],NULL) && !store[1].stats_rx_unique);
    puts("[PASS] V4 automatic replay: bounded stale OFFER challenge, stale CONFIRM/DATA rejected across reboot");
    /* Restore scheduling on both sides; genuine fresh encounter recovers.
       Initiator never reset and retains original exact record. */
    limit=air.clock_us+180000000ull;
    while(air.clock_us<limit && !(idle() && node[1].completed_encounters &&
          ltv_store_count_active(&store[1],NULL)==1))step(true);
    CHECK(idle() && node[1].completed_encounters==1 && node[1].sessions==1);
    exact(0);exact(1);
    CHECK(store[1].stats_rx_unique==1);
    puts("[PASS] V4 automatic reboot recovery: fresh session and exact record re-delivery");
}
