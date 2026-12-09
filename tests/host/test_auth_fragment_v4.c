#include "dtn_fragment_v4.h"
#include "dtn_bundle_store.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(c) do {if(!(c)){fprintf(stderr,"[FAIL] fragment V4 %d: %s\n",__LINE__,#c);exit(1);}}while(0)
static void establish(ltv_auth_session_t *a,ltv_auth_session_t *b)
{
    uint8_t key[32]={1},ni[16]={2},nr[16]={3},o[16],ac[16],c[16];
    CHECK(ltv_auth_begin(a,key,1,2,7,ni,o));
    CHECK(ltv_auth_reply(b,key,1,2,7,ni,o,nr,ac));
    CHECK(ltv_auth_accept(a,key,nr,ac,c));CHECK(ltv_auth_confirm(b,c));
}
static bool equal_record(const ltv_data_burst_frame_t *a,const ltv_data_burst_frame_t *b)
{
    return a->session_id==b->session_id && a->burst_id==b->burst_id && a->slot_idx==b->slot_idx &&
        a->end_of_burst==b->end_of_burst && a->priority==b->priority && a->origin_id==b->origin_id &&
        a->bundle_seq==b->bundle_seq && a->frag_idx==b->frag_idx && a->frag_total==b->frag_total &&
        a->payload_len==b->payload_len && !memcmp(a->payload,b->payload,a->payload_len);
}
void test_auth_fragment_v4(void)
{
    ltv_auth_session_t a={0},b={0};establish(&a,&b);
    ltv_v4_record_rx_t rx={0};
    ltv_data_burst_frame_t f={.session_id=7,.burst_id=1,.slot_idx=0,.end_of_burst=true,
        .origin_id=3,.bundle_seq=1,.frag_total=1,.priority=LTV_PRIO_TELEMETRY_RECENT},out;
    uint8_t wire[255],bad[255];
    for(unsigned i=0;i<240u;i++) f.payload[i]=(uint8_t)(i^0x5a);
    for(unsigned n=0;n<=240u;n++){
        f.payload_len=(uint8_t)n;ltv_v4_record_reset(&rx);
        memset(&out,0,sizeof(out));out.bundle_seq=999;
        size_t count=ltv_v4_record_parts(&f);
        CHECK(count==(n<=220u?1u:2u));
        CHECK(!ltv_v4_record_seal(&a,&f,count,wire,sizeof(wire)));
        size_t w=ltv_v4_record_seal(&a,&f,0,wire,sizeof(wire));
        CHECK(w==(count==1u?n+35u:255u));
        memcpy(bad,wire,w);bad[w-1]^=1u;
        CHECK(ltv_v4_record_open(&b,&rx,bad,w,&out)==LTV_V4_RECORD_REJECT && !rx.seen && out.bundle_seq==999);
        CHECK(ltv_v4_record_open(&b,&rx,wire,w,&out)==(count==1u?LTV_V4_RECORD_COMPLETE:LTV_V4_RECORD_PARTIAL));
        if(count==2u){
            CHECK(out.bundle_seq==999);
            CHECK(ltv_v4_record_open(&b,&rx,wire,w,&out)==LTV_V4_RECORD_REJECT);
            w=ltv_v4_record_seal(&a,&f,1,wire,sizeof(wire));
            CHECK(w==n-218u+37u);
            CHECK(ltv_v4_record_open(&b,&rx,wire,w,&out)==LTV_V4_RECORD_COMPLETE);
        }
        CHECK(equal_record(&f,&out));
    }
    f.payload_len=240;ltv_v4_record_reset(&rx);
    size_t w=ltv_v4_record_seal(&a,&f,1,wire,sizeof(wire));
    CHECK(w==59u && ltv_v4_record_open(&b,&rx,wire,w,&out)==LTV_V4_RECORD_PARTIAL);
    /* Missing first piece, fresh retry can reconstruct; wrong identity cannot mix. */
    f.slot_idx=1;w=ltv_v4_record_seal(&a,&f,0,wire,sizeof(wire));
    CHECK(ltv_v4_record_open(&b,&rx,wire,w,&out)==LTV_V4_RECORD_REJECT);
    f.slot_idx=0;w=ltv_v4_record_seal(&a,&f,0,wire,sizeof(wire));
    CHECK(ltv_v4_record_open(&b,&rx,wire,w,&out)==LTV_V4_RECORD_COMPLETE && equal_record(&f,&out));
    f.payload[0]^=1;w=ltv_v4_record_seal(&a,&f,0,wire,sizeof(wire));
    CHECK(ltv_v4_record_open(&b,&rx,wire,w,&out)==LTV_V4_RECORD_REJECT);
    f.payload[0]^=1;w=ltv_v4_record_seal(&a,&f,0,wire,sizeof(wire));
    CHECK(ltv_v4_record_open(&b,&rx,wire,w,&out)==LTV_V4_RECORD_COMPLETE && equal_record(&f,&out));
    /* Actual store admission and unchanged reassembly stride for 900 B. */
    static ltv_bundle_store_t store;ltv_store_init(&store,2);
    uint8_t expected[900];for(size_t i=0;i<sizeof(expected);i++)expected[i]=(uint8_t)(i*7u);
    f.bundle_seq=2;f.frag_total=4;f.priority=LTV_PRIO_LARGE_FRAGMENT;
    for(uint8_t i=0;i<4u;i++){
        f.frag_idx=i;f.slot_idx=i;f.end_of_burst=i==3u;
        f.payload_len=i==3u?180u:240u;memcpy(f.payload,expected+(size_t)i*240u,f.payload_len);
        ltv_v4_record_reset(&rx);
        size_t count=ltv_v4_record_parts(&f);
        for(size_t p=0;p<count;p++){
            w=ltv_v4_record_seal(&a,&f,p,wire,sizeof(wire));
            CHECK(w && ltv_v4_record_open(&b,&rx,wire,w,&out)==
                  (p+1u==count?LTV_V4_RECORD_COMPLETE:LTV_V4_RECORD_PARTIAL));
            if(p+1u<count) CHECK(ltv_store_count_active(&store,NULL)==i);
        }
        CHECK(equal_record(&f,&out));
        bool dup=false,complete=false;
        CHECK(ltv_store_ingest_burst_frame(&store,&out,1,&dup,&complete) && !dup && complete==(i==3u));
        CHECK(ltv_store_ingest_burst_frame(&store,&out,1,&dup,&complete) && dup);
    }
    const ltv_reasm_entry_t *e=ltv_store_find_reassembled(&store,3,2);
    CHECK(e && e->total_len==900u && !memcmp(e->data,expected,900u));
    puts("[PASS] V4 transport segmentation: 0..240 B, loss/retry, identity conflicts, replay and exact 900 B store reassembly");
}
