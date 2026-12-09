#include "dtn_fsm_v4.h"
#include "mock_air.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(c) do{if(!(c)){fprintf(stderr,"[FAIL] radio V4 %d: %s\n",__LINE__,#c);exit(1);}}while(0)
typedef struct {uint8_t key_byte,nonce_id;unsigned seq;bool entropy_ok;} cred_t;
static bool get_key(void *ctx,uint16_t peer,uint8_t k[32])
{cred_t *c=ctx;if(!peer || !c->key_byte)return false;memset(k,c->key_byte,32);return true;}
static bool get_nonce(void *ctx,uint8_t *p,size_t n)
{cred_t *c=ctx;if(!c->entropy_ok || n!=16)return false;memset(p,0,n);p[0]=c->nonce_id;p[1]=(uint8_t)++c->seq;return true;}
static ltv_mock_air_medium_t air;
static ltv_mock_radio_node_t ma,mb;
static ltv_radio_hal_t ra,rb;
static ltv_v4_node_t a,b;
static ltv_bundle_store_t sa,sb;
static cred_t ca,cb;
static ltv_radio_status_t (*real_tx)(ltv_radio_hal_t *,const uint8_t *,uint8_t,uint32_t);
static unsigned drop_ack,ack_count;
static ltv_radio_status_t tx_b(ltv_radio_hal_t *r,const uint8_t *p,uint8_t n,uint32_t timeout)
{
    if(n>=2u && p[1]==0x48u){
        ack_count++;
        if(drop_ack){
            drop_ack--;air.loss_permille[1][0]=1000;
            ltv_radio_status_t s=real_tx(r,p,n,timeout);air.loss_permille[1][0]=0;return s;
        }
    }
    return real_tx(r,p,n,timeout);
}
static void drive(unsigned steps)
{
    for(unsigned i=0;i<steps;i++){
        ltv_v4_node_tick(&a,air.clock_us);ltv_v4_node_tick(&b,air.clock_us);
        ltv_mock_air_advance_us(&air,10000u);
        if(a.state==LTV_V4_NODE_IDLE && b.state==LTV_V4_NODE_IDLE)return;
    }
}
void test_auth_radio_v4(void)
{
    ltv_board_config_t board;ltv_band_plan_t plan;
    ltv_lora_make_board_config(LTV_BOARD_PRESET_HELTEC_V4,&board);
    ltv_lora_make_band_plan(board.band,false,&plan);
    ltv_mock_air_init(&air,17);ltv_store_init(&sa,1);ltv_store_init(&sb,2);
    CHECK(ltv_mock_radio_bind(&ra,&ma,&air,&board)==LTV_RADIO_OK);
    CHECK(ltv_mock_radio_bind(&rb,&mb,&air,&board)==LTV_RADIO_OK);
    ca=(cred_t){1,1,0,true};cb=(cred_t){1,2,0,true};
    ltv_v4_node_cfg_t c={.node_id=1,.peer_id=2,.role=LTV_ROLE_BOAT_MOBILE,
        .max_slots=4,.fixed_mod=plan.discovery_mod,.key=get_key,.entropy=get_nonce,.security_ctx=&ca};
    CHECK(ltv_v4_node_init(&a,&c,&ra,&sa));
    c.node_id=2;c.peer_id=1;c.max_slots=2;c.security_ctx=&cb;
    CHECK(ltv_v4_node_init(&b,&c,&rb,&sb));
    real_tx=rb.transmit;rb.transmit=tx_b;drop_ack=1;ack_count=0;
    uint8_t data[240];for(unsigned i=0;i<240;i++)data[i]=(uint8_t)(i*7u);
    CHECK(ltv_store_enqueue_bundle(&sa,LTV_PRIO_TELEMETRY_RECENT,1,data,sizeof(data),NULL));
    CHECK(ltv_store_enqueue_bundle(&sb,LTV_PRIO_URGENT,1,data,20,NULL));
    ca.entropy_ok=false;CHECK(!ltv_v4_node_start(&a,air.clock_us) && !air.total_transmissions);
    ca.entropy_ok=true;
    CHECK(ltv_v4_node_start(&a,air.clock_us));
    drive(18000);
    CHECK(a.state==LTV_V4_NODE_IDLE && b.state==LTV_V4_NODE_IDLE);
    CHECK(a.sessions==1 && b.sessions==1 && ack_count>=2 && a.handshake_retries>=1);
    CHECK(a.sacks_rx && b.sacks_rx && !a.timeouts && !b.timeouts);
    CHECK(ltv_store_count_active(&sa,NULL)==2 && ltv_store_count_active(&sb,NULL)==2);
    bool found=false;for(size_t i=0;i<LTV_STORE_MAX_ITEMS;i++){
        const ltv_store_item_t *it=&sb.items[i];
        if(it->valid && it->origin_id==1){CHECK(it->payload_len==240 && !memcmp(it->payload,data,240));found=true;}
    }
    CHECK(found && !sa.stats_gateway_purged && !sb.stats_gateway_purged);
    cb.key_byte=2;CHECK(ltv_v4_node_start(&a,air.clock_us));drive(18000);
    CHECK(a.state==LTV_V4_NODE_IDLE && b.state==LTV_V4_NODE_IDLE &&
          a.sessions==1 && b.sessions==1 && a.timeouts==1 && b.security_errors);
    printf("[PASS] V4 fixed-profile radio FSM: lost handshake ACK recovery, bidirectional segmented transfer, bad key and entropy gate (node RAM %zu B)\n",sizeof(a));
}
