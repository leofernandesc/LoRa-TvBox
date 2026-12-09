#include "dtn_burst_v4.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(c) do {if(!(c)){fprintf(stderr,"[FAIL] burst V4 %d: %s\n",__LINE__,#c);exit(1);}}while(0)
static ltv_v4_hs_t ha,hb;
static ltv_v4_burst_t a,b;
static ltv_bundle_store_t sa,sb;
static void handshake(void)
{
    uint8_t key[32]={1},ni[16]={2},nr[16]={3},o[255],ac[255],c[255],ack[255];
    ltv_handshake_frame_t f={.pkt_type=LTV_PKT_HS_OFFER,.src_id=1,.dst_id=2,.session_id=7,
        .negotiated_sf=7,.negotiated_bw_khz=125,.negotiated_cr_denom=5,.max_burst_packets=8};
    ltv_store_build_inventory(&sa,&f.inventory,NULL);
    size_t on=ltv_v4_hs_begin(&ha,key,&f,ni,o,sizeof(o));CHECK(on);
    f.pkt_type=LTV_PKT_HS_ACCEPT;f.src_id=2;f.dst_id=1;f.max_burst_packets=4;
    ltv_store_build_inventory(&sb,&f.inventory,NULL);
    size_t an=ltv_v4_hs_reply(&hb,key,o,on,&f,nr,ac,sizeof(ac));CHECK(an);
    size_t cn=ltv_v4_hs_accept(&ha,key,ac,an,c,sizeof(c));CHECK(cn);
    CHECK(!ltv_v4_burst_bind(&a,&ha,&sa));
    size_t dn=ltv_v4_hs_confirm(&hb,c,cn,ack,sizeof(ack));CHECK(dn);
    CHECK(ltv_v4_hs_finish(&ha,ack,dn));
}
static uint8_t exchange_sack(uint8_t turn)
{
    uint8_t wire[255],bad[255],flags=0;
    size_t n=ltv_v4_burst_rx_sack(&b,false,turn,-90,5,wire,sizeof(wire));CHECK(n==41);
    memcpy(bad,wire,n);bad[n-1]^=1;
    CHECK(!ltv_v4_burst_tx_sack(&a,bad,n,&flags));
    CHECK(ltv_v4_burst_tx_sack(&a,wire,n,&flags));
    CHECK(!ltv_v4_burst_tx_sack(&a,wire,n,&flags));
    return flags;
}
void test_auth_burst_v4(void)
{
    ltv_store_init(&sa,1);ltv_store_init(&sb,2);
    uint8_t data[240],wire[255],bad[255];
    for(size_t i=0;i<sizeof(data);i++)data[i]=(uint8_t)(i*3u);
    CHECK(ltv_store_enqueue_bundle(&sa,LTV_PRIO_TELEMETRY_RECENT,1,data,240,NULL));
    CHECK(ltv_store_enqueue_bundle(&sa,LTV_PRIO_URGENT,2,data,100,NULL));
    handshake();CHECK(ltv_v4_burst_bind(&a,&ha,&sa));CHECK(ltv_v4_burst_bind(&b,&hb,&sb));
    CHECK(a.max_slots==4 && b.max_slots==4);
    CHECK(ltv_v4_burst_tx_begin(&a) && ltv_v4_burst_rx_begin(&b) && a.count==2);
    size_t n=ltv_v4_burst_tx_next(&a,wire,sizeof(wire));CHECK(n==135);
    memcpy(bad,wire,n);bad[n-1]^=1;
    CHECK(!ltv_v4_burst_rx_ingest(&b,bad,n) && !b.rx_bitmap);
    CHECK(ltv_v4_burst_rx_ingest(&b,wire,n) && b.rx_bitmap==1);
    CHECK(!ltv_v4_burst_rx_ingest(&b,wire,n));
    /* Drop piece 0 of final record; last piece must not ACK partial data. */
    CHECK(ltv_v4_burst_tx_next(&a,wire,sizeof(wire))==255);
    n=ltv_v4_burst_tx_next(&a,wire,sizeof(wire));CHECK(n==59 && ltv_v4_burst_tx_done(&a));
    CHECK(ltv_v4_burst_rx_ingest(&b,wire,n) && b.rx_bitmap==1 && ltv_v4_burst_rx_end_seen(&b));
    CHECK(ltv_store_count_active(&sb,NULL)==1);
    CHECK(exchange_sack(LTV_SACK_FLAG_CONTINUE)==(LTV_SACK_FLAG_VOLATILE_OK|LTV_SACK_FLAG_CONTINUE));
    CHECK(sa.items[0].last_acked_peer==0 && sa.items[1].last_acked_peer==2);
    CHECK(ltv_v4_burst_tx_begin(&a) && a.count==1 && ltv_v4_burst_rx_begin(&b));
    n=ltv_v4_burst_tx_next(&a,wire,sizeof(wire));CHECK(n==255);
    CHECK(ltv_v4_burst_rx_ingest(&b,wire,n) && b.rx_bitmap==0);
    n=ltv_v4_burst_tx_next(&a,wire,sizeof(wire));CHECK(n==59);
    CHECK(ltv_v4_burst_rx_ingest(&b,wire,n) && b.rx_bitmap==1 && ltv_store_count_active(&sb,NULL)==2);
    CHECK(exchange_sack(LTV_SACK_FLAG_CONTINUE)==(LTV_SACK_FLAG_VOLATILE_OK|LTV_SACK_FLAG_CONTINUE));
    CHECK(sa.items[0].last_acked_peer==2 && !sa.items[0].replica_count && !sa.stats_gateway_purged);
    bool found=false;
    for(size_t i=0;i<LTV_STORE_MAX_ITEMS;i++) if(sb.items[i].valid && sb.items[i].bundle_seq==1){
        CHECK(sb.items[i].payload_len==240 && !memcmp(sb.items[i].payload,data,240));found=true;
    }
    CHECK(found);
    /* Empty turn after all records acknowledged. */
    CHECK(ltv_v4_burst_tx_begin(&a) && !a.count && ltv_v4_burst_rx_begin(&b));
    n=ltv_v4_burst_tx_next(&a,wire,sizeof(wire));CHECK(n==25);
    CHECK(ltv_v4_burst_rx_ingest(&b,wire,n) && b.rx_empty && !b.rx_bitmap);
    CHECK(exchange_sack(LTV_SACK_FLAG_TURN_HANDOFF)==(LTV_SACK_FLAG_VOLATILE_OK|LTV_SACK_FLAG_TURN_HANDOFF));
    /* Reverse direction, independently numbered bursts and full-store backpressure. */
    CHECK(ltv_store_enqueue_bundle(&sb,LTV_PRIO_URGENT,3,data,20,NULL));
    CHECK(ltv_v4_burst_tx_begin(&b) && b.tx_id==1 && b.count==1 && ltv_v4_burst_rx_begin(&a));
    for(size_t i=0;i<LTV_STORE_MAX_ITEMS;i++) sa.items[i].valid=true;
    n=ltv_v4_burst_tx_next(&b,wire,sizeof(wire));CHECK(n==55);
    CHECK(ltv_v4_burst_rx_ingest(&a,wire,n) && !a.rx_bitmap);
    n=ltv_v4_burst_rx_sack(&a,false,LTV_SACK_FLAG_SESSION_COMPLETE,-80,4,wire,sizeof(wire));CHECK(n==41);
    uint8_t flags;CHECK(ltv_v4_burst_tx_sack(&b,wire,n,&flags) && flags==(LTV_SACK_FLAG_VOLATILE_OK|LTV_SACK_FLAG_SESSION_COMPLETE));
    CHECK(!sb.stats_gateway_purged);
    ltv_v4_hs_reset(&ha);CHECK(!ltv_v4_burst_tx_begin(&a));
    ltv_v4_burst_reset(&a);ltv_v4_burst_reset(&b);ltv_v4_hs_reset(&hb);
    puts("[PASS] V4 authenticated burst/store integration: partial logical ACK, retry, exact record, reverse turn and backpressure");
}
