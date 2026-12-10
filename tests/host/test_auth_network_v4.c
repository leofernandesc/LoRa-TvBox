#include "dtn_fsm_v4.h"
#include "mock_air.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if(!(c)){fprintf(stderr,"[FAIL] V4 automatic network %d: %s (t=%llu us)\n",__LINE__,#c,(unsigned long long)air.clock_us);exit(1);} } while(0)
#define NODES 3u

typedef struct {uint16_t id;uint32_t seq;unsigned lookups;} credentials_t;
static ltv_mock_air_medium_t air;
static ltv_mock_radio_node_t mr[NODES];
static ltv_radio_hal_t radio[NODES];
static ltv_v4_node_t node[NODES];
static ltv_v4_peers_t peers[NODES];
static ltv_bundle_store_t store[NODES];
static credentials_t cred[NODES];
static ltv_lora_modulation_t mod;
static uint8_t payload[900];
static uint64_t measured_airtime[NODES];
static unsigned attempted_tx[NODES];
static unsigned cad_injected;
static ltv_radio_status_t (*base_tx)(ltv_radio_hal_t *,const uint8_t *,uint8_t,uint32_t);
static ltv_radio_status_t (*base_cad)(ltv_radio_hal_t *,bool *);

static bool keyfn(void *ctx,uint16_t peer,uint8_t k[32])
{
    credentials_t *c=ctx;c->lookups++;
    unsigned a=c->id<peer?c->id:peer,b=c->id<peer?peer:c->id;
    /* Test fixture only: distinct deterministic keys for AB, BC and absent D. */
    if(!((a==1 && (b==2 || b==4)) || (a==2 && b==3)))return false;
    memset(k,(int)(a*16u+b),32);return true;
}
static bool entropy(void *ctx,uint8_t *p,size_t n)
{
    credentials_t *c=ctx;if(n!=16)return false;
    uint32_t s=++c->seq;memset(p,0,n);
    p[0]=(uint8_t)c->id;p[1]=0x6d;
    p[12]=(uint8_t)(s>>24);p[13]=(uint8_t)(s>>16);
    p[14]=(uint8_t)(s>>8);p[15]=(uint8_t)s;
    return true;
}
static ltv_radio_status_t tx(ltv_radio_hal_t *r,const uint8_t *p,uint8_t len,uint32_t timeout)
{
    unsigned i=((ltv_mock_radio_node_t *)r->impl)->node_index;
    CHECK(i<NODES && len>=2 && p[0]==LTV_DTN_MAGIC && p[1]>>4==LTV_DTN_V4_VERSION);
    CHECK(peers[i].active_peer && node[i].cfg.peer_id==peers[i].active_peer);
    CHECK(node[i].state!=LTV_V4_NODE_IDLE);
    uint8_t type=p[1]&15u;
    if(type==LTV_PKT_HS_OFFER){
        CHECK(len>=8);
        uint16_t src=(uint16_t)(((uint16_t)p[2]<<8)|p[3]);
        uint16_t dst=(uint16_t)(((uint16_t)p[4]<<8)|p[5]);
        CHECK(src==i+1u && dst==peers[i].active_peer && src<dst);
    }
    measured_airtime[i]+=ltv_lora_time_on_air_us(&r->active_mod,len);
    attempted_tx[i]++;
    CHECK(node[i].airtime_charged_us==measured_airtime[i]);
    return base_tx(r,p,len,timeout);
}
static ltv_radio_status_t cad(ltv_radio_hal_t *r,bool *busy)
{
    ltv_radio_status_t st=base_cad(r,busy);
    /* Deterministic contention input; Mock Air serializes blocking TX. */
    if(st==LTV_RADIO_OK && cad_injected<3u && r==&radio[0]){
        *busy=true;cad_injected++;
    }
    return st;
}
static void link(unsigned a,unsigned b,bool reachable)
{
    int16_t rssi=reachable?-82:-140;
    uint16_t loss=reachable?0u:1000u;
    ltv_mock_air_set_link(&air,a,b,rssi,8,loss);
    ltv_mock_air_set_link(&air,b,a,rssi,8,loss);
}
static void setup(void)
{
    const uint16_t ids[NODES][2]={{4,2},{1,3},{2,0}};
    const size_t counts[NODES]={2,2,1};
    ltv_board_config_t b;ltv_band_plan_t p;
    ltv_lora_make_board_config(LTV_BOARD_PRESET_HELTEC_V4,&b);
    ltv_lora_make_band_plan(b.band,false,&p);mod=p.discovery_mod;
    ltv_mock_air_init(&air,127);
    memset(measured_airtime,0,sizeof(measured_airtime));
    memset(attempted_tx,0,sizeof(attempted_tx));cad_injected=0;
    for(unsigned i=0;i<NODES;i++){
        uint16_t id=(uint16_t)(i+1u);cred[i]=(credentials_t){.id=id};
        ltv_store_init(&store[i],id);
        CHECK(ltv_mock_radio_bind(&radio[i],&mr[i],&air,&b)==LTV_RADIO_OK);
        base_tx=radio[i].transmit;base_cad=radio[i].cad_check;
        radio[i].transmit=tx;radio[i].cad_check=cad;
        ltv_v4_node_cfg_t cfg={.node_id=id,.role=LTV_ROLE_BOAT_MOBILE,.max_slots=2,
            .fixed_mod=mod,.key=keyfn,.entropy=entropy,.security_ctx=&cred[i]};
        CHECK(ltv_v4_node_init_auto(&node[i],&cfg,&radio[i],&store[i],&peers[i],
                                  ids[i],counts[i],air.clock_us));
    }
    link(0,1,true);link(1,2,false);link(0,2,false);
    for(unsigned i=0;i<sizeof(payload);i++)payload[i]=(uint8_t)(i*13u+i/7u);
    uint32_t seq=0;
    CHECK(ltv_store_enqueue_bundle(&store[0],LTV_PRIO_TELEMETRY_RECENT,1,payload,sizeof(payload),&seq));
    CHECK(seq==1 && ltv_store_count_active(&store[0],NULL)==4u);
    CHECK(!air.total_transmissions);
}
static void step(void)
{
    for(unsigned i=0;i<NODES;i++){
        ltv_v4_node_tick(&node[i],air.clock_us);
        CHECK(node[i].state!=LTV_V4_NODE_FAULT);
        CHECK((node[i].state==LTV_V4_NODE_IDLE)==(peers[i].active_peer==0));
        CHECK(node[i].cfg.peer_id==peers[i].active_peer);
        CHECK(node[i].airtime_credit_us<=LTV_V4_AUTO_AIRTIME_CAP_US);
        CHECK(measured_airtime[i]<=LTV_V4_AUTO_AIRTIME_CAP_US+
              air.clock_us/LTV_V4_AUTO_AIRTIME_REFILL_DIV);
        CHECK(!store[i].stats_gateway_purged);
    }
    ltv_mock_air_advance_us(&air,10000u);
}
static bool complete_at(unsigned i)
{
    const ltv_reasm_entry_t *e=ltv_store_find_reassembled(&store[i],1,1);
    return e && e->total_len==sizeof(payload) && !memcmp(e->data,payload,sizeof(payload));
}
static void exact_fragments(unsigned i)
{
    unsigned mask=0;
    for(size_t j=0;j<LTV_STORE_MAX_ITEMS;j++){
        const ltv_store_item_t *it=&store[i].items[j];if(!it->valid)continue;
        CHECK(it->origin_id==1 && it->bundle_seq==1 && it->frag_total==4 &&
              it->frag_idx<4 && it->priority==LTV_PRIO_LARGE_FRAGMENT && !it->delivered_to_gateway);
        unsigned bit=1u<<it->frag_idx;CHECK(!(mask&bit));mask|=bit;
        size_t off=(size_t)it->frag_idx*240u,len=sizeof(payload)-off;
        if(len>240u)len=240u;
        CHECK(it->payload_len==len && !memcmp(it->payload,payload+off,len));
    }
    CHECK(mask==15u && ltv_store_count_active(&store[i],NULL)==4u);
}
static bool finished_pair(unsigned a,unsigned b)
{
    const ltv_v4_peer_t *x=ltv_v4_peers_get(&peers[a],(uint16_t)(b+1));
    const ltv_v4_peer_t *y=ltv_v4_peers_get(&peers[b],(uint16_t)(a+1));
    return x && y && x->authenticated && y->authenticated &&
        !peers[a].active_peer && !peers[b].active_peer;
}
void test_auth_network_v4(void)
{
    setup();
    /* All three FSMs run autonomously. AB contact exists; BC and AC do not.
       A tries absent D first, and B may independently attempt C. */
    uint64_t limit=air.clock_us+300000000ull;
    while(air.clock_us<limit && !(complete_at(1) && finished_pair(0,1)))step();
    CHECK(complete_at(1) && finished_pair(0,1));
    CHECK(!ltv_store_count_active(&store[2],NULL));
    CHECK(ltv_v4_peers_get(&peers[0],4)->failures>0 &&
          !ltv_v4_peers_get(&peers[0],4)->authenticated);
    CHECK(cad_injected==3u && node[0].cad_busy>=3u);
    exact_fragments(0);exact_fragments(1);
    uint64_t ab_time=air.clock_us;
    /* Move B out of A's range, into C's range. No reset/reconfiguration or
       explicit start. B carries the exact original record in its RAM store. */
    link(0,1,false);link(1,2,true);
    limit=air.clock_us+600000000ull;
    while(air.clock_us<limit && !(complete_at(2) && finished_pair(1,2)))step();
    CHECK(complete_at(2) && finished_pair(1,2));
    for(unsigned i=0;i<NODES;i++){
        exact_fragments(i);
        CHECK(node[i].airtime_charged_us==measured_airtime[i] &&
              node[i].physical_tx==attempted_tx[i] && !store[i].stats_gateway_purged);
    }
    CHECK(store[1].stats_rx_unique==4 && store[2].stats_rx_unique==4);
    printf("[PASS] V4 automatic multihop: 900 B exact, absent peer backoff, intermittent contacts and modeled airtime (AB=%llu ms, ABC=%llu ms, TX=%u)\n",
           (unsigned long long)(ab_time/1000u),(unsigned long long)(air.clock_us/1000u),air.total_transmissions);
}
