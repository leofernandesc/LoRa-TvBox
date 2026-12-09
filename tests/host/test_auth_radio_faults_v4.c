#include "dtn_fsm_v4.h"
#include "mock_air.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(c) do {if(!(c)){fprintf(stderr,"[FAIL] V4 fault campaign %d: %s\n",__LINE__,#c);exit(1);}}while(0)

typedef struct {uint8_t id,peer,key_byte;uint32_t seq;} cred_t;
static bool get_key(void *ctx,uint16_t peer,uint8_t k[32])
{
    cred_t *c=ctx;
    if(peer!=c->peer || !c->key_byte)return false;
    memset(k,c->key_byte,32);return true;
}
/* Test only: same 16-bit SID across encounters, distinct full nonces. */
static bool get_nonce(void *ctx,uint8_t *p,size_t len)
{
    cred_t *c=ctx;if(len!=16)return false;
    memset(p,0,len);p[0]=c->id;p[1]=0x55;
    uint32_t s=++c->seq;
    p[12]=(uint8_t)(s>>24);p[13]=(uint8_t)(s>>16);
    p[14]=(uint8_t)(s>>8);p[15]=(uint8_t)s;return true;
}
static ltv_mock_air_medium_t air;
static ltv_mock_radio_node_t mr[3];
static ltv_radio_hal_t radio[3];
static ltv_v4_node_t node[3];
static ltv_bundle_store_t store[3];
static cred_t cred[3];
static ltv_lora_modulation_t mod;
static ltv_radio_status_t (*base_tx)(ltv_radio_hal_t *,const uint8_t *,uint8_t,uint32_t);
static ltv_radio_status_t (*base_cad)(ltv_radio_hal_t *,bool *);
static unsigned drop_src,drop_dst,drop_type,drop_remaining,drop_piece;
static unsigned dropped,busy_once;
static uint8_t capture[255],capture_len;
static bool capture_data;
static uint8_t payload[240];

static ltv_radio_status_t wrapped_tx(ltv_radio_hal_t *r,const uint8_t *p,uint8_t n,uint32_t timeout)
{
    unsigned src=((ltv_mock_radio_node_t *)r->impl)->node_index;
    unsigned type=n>=2u?p[1]&0x0fu:0;
    if(capture_data && src==0 && type==LTV_V4_PKT_DATA_PIECE && n>16u && p[16]==0u){
        memcpy(capture,p,n);capture_len=n;capture_data=false;
    }
    bool hit=drop_remaining && src==drop_src && type==drop_type &&
        (drop_piece==255u || (n>16u && p[16]==drop_piece));
    uint16_t old=0;
    if(hit){old=air.loss_permille[src][drop_dst];air.loss_permille[src][drop_dst]=1000;
        drop_remaining--;dropped++;}
    ltv_radio_status_t st=base_tx(r,p,n,timeout);
    if(hit)air.loss_permille[src][drop_dst]=old;
    return st;
}
static ltv_radio_status_t wrapped_cad(ltv_radio_hal_t *r,bool *busy)
{
    ltv_radio_status_t st=base_cad(r,busy);
    if(st==LTV_RADIO_OK && busy_once && r==&radio[0]){
        busy_once--;*busy=true;
    }
    return st;
}
static void config(unsigned i,unsigned peer,uint8_t key_byte)
{
    cred[i].peer=(uint8_t)(peer+1u);cred[i].key_byte=key_byte;
    ltv_v4_node_cfg_t c={.node_id=(uint16_t)(i+1u),.peer_id=(uint16_t)(peer+1u),
        .role=LTV_ROLE_BOAT_MOBILE,.max_slots=4,.fixed_mod=mod,
        .key=get_key,.entropy=get_nonce,.security_ctx=&cred[i]};
    CHECK(ltv_v4_node_init(&node[i],&c,&radio[i],&store[i]));
}
static void setup(void)
{
    ltv_board_config_t board;ltv_band_plan_t plan;
    ltv_lora_make_board_config(LTV_BOARD_PRESET_HELTEC_V4,&board);
    ltv_lora_make_band_plan(board.band,false,&plan);mod=plan.discovery_mod;
    ltv_mock_air_init(&air,123);
    for(unsigned i=0;i<3;i++){
        ltv_store_init(&store[i],(uint16_t)(i+1u));
        cred[i]=(cred_t){.id=(uint8_t)(i+1u)};
        CHECK(ltv_mock_radio_bind(&radio[i],&mr[i],&air,&board)==LTV_RADIO_OK);
        base_tx=radio[i].transmit;base_cad=radio[i].cad_check;
        radio[i].transmit=wrapped_tx;radio[i].cad_check=wrapped_cad;
    }
    config(0,1,0x11);config(1,0,0x11);config(2,1,0x22);
    /* No direct A-C contact. */
    ltv_mock_air_set_link(&air,0,2,-82,8,1000);
    ltv_mock_air_set_link(&air,2,0,-82,8,1000);
    drop_remaining=0;drop_piece=255;dropped=0;busy_once=0;
    capture_len=0;capture_data=false;
    for(unsigned i=0;i<240;i++)payload[i]=(uint8_t)(i*13u+3u);
    CHECK(ltv_store_enqueue_bundle(&store[0],LTV_PRIO_TELEMETRY_RECENT,1,payload,240,NULL));
}
static void step(void)
{
    for(unsigned i=0;i<3;i++)ltv_v4_node_tick(&node[i],air.clock_us);
    ltv_mock_air_advance_us(&air,10000u);
}
static bool idle(void)
{
    for(unsigned i=0;i<3;i++)if(node[i].state!=LTV_V4_NODE_IDLE)return false;
    return true;
}
static void drive(void)
{
    for(unsigned i=0;i<18000u && !idle();i++)step();
    CHECK(idle());
    for(unsigned i=0;i<3;i++)CHECK(!store[i].stats_gateway_purged &&
        node[i].hs.phase==LTV_V4_HS_IDLE && node[i].burst.hs==NULL);
}
static void start(unsigned i){CHECK(ltv_v4_node_start(&node[i],air.clock_us));}
static void exact(unsigned i)
{
    CHECK(ltv_store_count_active(&store[i],NULL)==1);
    bool found=false;
    for(unsigned j=0;j<LTV_STORE_MAX_ITEMS;j++){
        const ltv_store_item_t *it=&store[i].items[j];
        if(it->valid){
            CHECK(it->origin_id==1 && it->bundle_seq==1 && !it->frag_idx &&
                  it->frag_total==1 && it->payload_len==240 &&
                  !memcmp(it->payload,payload,240));found=true;
        }
    }
    CHECK(found);
}
static void loss(unsigned src,unsigned dst,unsigned type,unsigned piece,unsigned count)
{
    drop_src=src;drop_dst=dst;drop_type=type;drop_piece=piece;drop_remaining=count;
}
/* Inject bytes into a receiver FIFO as if the radio delivered them.
 * The regular FSM must reject legacy and stale authenticated frames. */
static void inject(unsigned dst,unsigned src,const uint8_t *p,uint8_t n)
{
    ltv_mock_radio_node_t *m=&mr[dst];
    CHECK(m->rx_count<LTV_MOCK_AIR_QUEUE_DEPTH);
    size_t tail=(m->rx_head+m->rx_count)%LTV_MOCK_AIR_QUEUE_DEPTH;
    ltv_mock_air_frame_t *f=&m->rx_fifo[tail];
    memset(f,0,sizeof(*f));f->src_index=src;f->mod=mod;f->len=n;memcpy(f->data,p,n);
    m->rx_count++;
}
static void first_rx(void)
{
    for(unsigned i=0;i<18000u;i++){
        step();
        if(node[0].state==LTV_V4_NODE_TX && node[1].state==LTV_V4_NODE_FIRST_RX &&
           node[0].burst.cursor==0 && node[0].burst.part==0)return;
    }
    CHECK(false);
}
void test_auth_radio_faults_v4(void)
{
    for(unsigned piece=0;piece<2;piece++){
        setup();loss(0,1,LTV_V4_PKT_DATA_PIECE,piece,1);start(0);drive();
        CHECK(dropped==1 && node[0].sacks_rx>=2 && !node[0].timeouts && !node[1].timeouts);
        exact(0);exact(1);
    }
    puts("[PASS] V4 RF fault injection: first/final segment loss and logical retry");

    setup();loss(0,1,LTV_V4_PKT_DATA_PIECE,255,2);start(0);drive();
    CHECK(dropped==2 && node[0].timeouts && !ltv_store_count_active(&store[1],NULL));
    exact(0);start(0);drive();exact(1);

    setup();loss(1,0,LTV_PKT_SACK,255,1);start(0);drive();
    CHECK(dropped==1 && node[0].timeouts);exact(0);exact(1);
    uint32_t unique=store[1].stats_rx_unique;start(0);drive();exact(1);
    CHECK(store[1].stats_rx_unique==unique);
    puts("[PASS] V4 RF fault injection: total DATA loss, lost SACK and new encounter recovery");

    setup();start(0);
    for(unsigned i=0;i<18000u && !node[1].burst.rx_seen;i++)step();
    CHECK(node[1].burst.rx_seen && !node[1].burst.rx_bitmap);
    CHECK(!ltv_store_count_active(&store[1],NULL));
    ltv_v4_node_abort(&node[1]);CHECK(!node[1].burst.hs);
    drive();exact(0);CHECK(!ltv_store_count_active(&store[1],NULL));
    start(0);drive();exact(1);
    puts("[PASS] V4 RF fault injection: receiver session reset discards partial record");

    setup();capture_data=true;start(0);drive();exact(1);CHECK(capture_len==255);
    /* Reinitialize only the receiver store to prove no stale data is admitted.
       Preserve entropy sequence, force same short SID with new full nonces. */
    uint16_t old_sid=(uint16_t)(((uint16_t)capture[2]<<8)|capture[3]);
    ltv_store_init(&store[1],2);config(1,0,0x11);
    start(0);first_rx();
    CHECK(node[1].hs.auth.session_id==old_sid && node[1].hs.auth.rx_highest==0);
    uint64_t deadline=node[1].deadline;uint32_t rx=node[1].physical_rx;
    uint8_t legacy[5];CHECK(ltv_encode_empty_turn(old_sid,1,legacy,sizeof(legacy))==5);
    inject(1,0,legacy,5);inject(1,0,capture,capture_len);
    ltv_v4_node_tick(&node[1],air.clock_us);
    CHECK(node[1].state==LTV_V4_NODE_FIRST_RX && node[1].deadline==deadline &&
          node[1].physical_rx==rx && node[1].hs.auth.rx_highest==0 &&
          !ltv_store_count_active(&store[1],NULL));
    drive();exact(1);
    puts("[PASS] V4 RF fault injection: same-SID stale authenticated DATA and V3 downgrade rejected");

    setup();busy_once=1;start(0);drive();
    CHECK(node[0].cad_busy==1);exact(1);
    /* Simultaneous explicit starts currently time out safely. Retry one side. */
    setup();start(0);start(1);drive();
    CHECK(!node[0].sessions && !node[1].sessions && node[0].timeouts && node[1].timeouts);
    exact(0);CHECK(!ltv_store_count_active(&store[1],NULL));
    start(0);drive();exact(1);
    puts("[PASS] V4 RF fault injection: CAD backoff and bounded simultaneous-start recovery");

    setup();start(0);drive();exact(0);exact(1);
    CHECK(!ltv_store_count_active(&store[2],NULL));
    /* Explicitly reconfigure B's authorized peer/key, retain B's store. */
    config(1,2,0x22);start(1);drive();exact(0);exact(1);exact(2);
    CHECK(node[2].sessions==1 && node[2].physical_rx>=2);
    puts("[PASS] V4 three-node store-carry-forward: distinct pairwise keys, exact original identity and no custody");
}
