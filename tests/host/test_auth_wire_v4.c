#include "dtn_wire_v4.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr,"[FAIL] V4 %d: %s\n",__LINE__,#c); exit(1); } } while (0)

static void establish(ltv_auth_session_t *a, ltv_auth_session_t *b, uint8_t delta)
{
    uint8_t key[32], ni[16], nr[16], offer[16], accept[16], confirm[16];
    for (unsigned i=0;i<32u;++i) key[i]=(uint8_t)i;
    for (unsigned i=0;i<16u;++i) { ni[i]=(uint8_t)(i+1u); nr[i]=(uint8_t)(i+17u+delta); }
    CHECK(ltv_auth_begin(a,key,1,2,0xf007,ni,offer));
    CHECK(ltv_auth_reply(b,key,1,2,0xf007,ni,offer,nr,accept));
    CHECK(ltv_auth_accept(a,key,nr,accept,confirm));
    CHECK(ltv_auth_confirm(b,confirm));
}

void test_auth_wire_v4(void)
{
    ltv_auth_session_t a={0}, b={0}, other_a={0}, other_b={0};
    establish(&a,&b,0);
    establish(&other_a,&other_b,32);
    uint8_t body[255], wire[255], bad[256], out[255];
    ltv_data_burst_frame_t data={.session_id=0xf007,.burst_id=1,
        .end_of_burst=true,.origin_id=1,.bundle_seq=1,.frag_total=1,
        .payload_len=3,.payload={0xaa,0xbb,0xcc}};
    size_t n=ltv_encode_data_burst(&data,body,sizeof(body));
    CHECK(n==18u);
    memset(out,0xa5,sizeof(out));
    CHECK(!ltv_v4_session_seal(&a,body,n,wire,n+19u) && a.tx_counter==0u);
    CHECK(ltv_v4_session_seal(&a,body,n,wire,sizeof(wire))==38u);
    static const uint8_t expected[38]={
        0xd7,0x44,0xf0,0x07,0x01,0x04,0x00,0x01,0x00,0x00,0x00,0x01,0x00,0x01,0x03,0xaa,0xbb,0xcc,
        0,0,0,1,0x82,0x47,0x4f,0x38,0xeb,0xd2,0xde,0x6a,0x44,0x8e,0x9a,0x87,0x3b,0x00,0x76,0x0f};
    CHECK(memcmp(wire,expected,sizeof(expected))==0);
    CHECK(!ltv_v4_session_open(&b,body,n,out,sizeof(out)));
    CHECK(!ltv_wire_peek_type(wire,38u));
    CHECK(!ltv_v4_session_open(&a,wire,38u,out,sizeof(out)));
    CHECK(!ltv_v4_session_open(&other_b,wire,38u,out,sizeof(out)));
    CHECK(!ltv_v4_session_open(&b,wire,38u,out,n-1u));
    for (size_t i=0;i<38u;++i) {
        memcpy(bad,wire,38u); bad[i]^=1u;
        CHECK(!ltv_v4_session_open(&b,bad,38u,out,sizeof(out)));
        CHECK(b.rx_highest==0u && out[0]==0xa5u);
    }
    for (size_t i=0;i<38u;++i)
        CHECK(!ltv_v4_session_open(&b,wire,i,out,sizeof(out)));
    memcpy(bad,wire,38u); bad[38]=0;
    CHECK(!ltv_v4_session_open(&b,bad,39u,out,sizeof(out)));
    CHECK(ltv_v4_session_open(&b,wire,38u,out,sizeof(out))==n);
    CHECK(memcmp(body,out,n)==0 && b.rx_highest==1u);
    CHECK(!ltv_v4_session_open(&b,wire,38u,out,sizeof(out)));
    data.payload_len=221u;
    n=ltv_encode_data_burst(&data,body,sizeof(body));
    CHECK(n==236u && !ltv_v4_session_seal(&a,body,n,wire,sizeof(wire)));
    CHECK(a.tx_counter==1u);
    data.payload_len=220u;
    data.origin_id=3; /* forwarded bundle: origin need not be sender */
    n=ltv_encode_data_burst(&data,body,sizeof(body));
    CHECK(n==235u && ltv_v4_session_seal(&a,body,n,wire,sizeof(wire))==255u);
    CHECK(ltv_v4_session_seal(&a,body,n,wire,sizeof(wire))==255u); /* gap */
    CHECK(ltv_v4_session_open(&b,wire,255u,out,sizeof(out))==n);
    CHECK(b.rx_highest==3u && memcmp(body,out,n)==0);
    CHECK(!ltv_v4_session_open(&b,bad,256u,out,sizeof(out)));
    n=ltv_encode_empty_turn(0xf008,1,body,sizeof(body));
    CHECK(!ltv_v4_session_seal(&a,body,n,wire,sizeof(wire)));
    n=ltv_encode_empty_turn(0xf007,1,body,sizeof(body));
    CHECK(ltv_v4_session_seal(&a,body,n,wire,sizeof(wire))==25u);
    CHECK(ltv_v4_session_open(&b,wire,25u,out,sizeof(out))==n);
    ltv_sack_frame_t sack={.session_id=0xf007,.responder_id=2,.burst_id=1,
        .sack_flags=LTV_SACK_FLAG_VOLATILE_OK|LTV_SACK_FLAG_CONTINUE,
        .rx_bitmap=1,.recommended_sf=7,.recommended_bw_khz=125};
    n=ltv_encode_sack(&sack,body,sizeof(body));
    CHECK(n==21u && ltv_v4_session_seal(&b,body,n,wire,sizeof(wire))==41u);
    CHECK(ltv_v4_session_open(&a,wire,41u,out,sizeof(out))==n);
    CHECK(memcmp(body,out,n)==0);
    sack.sack_flags|=LTV_SACK_FLAG_GATEWAY_CUSTODY;
    n=ltv_encode_sack(&sack,body,sizeof(body));
    CHECK(!ltv_v4_session_seal(&b,body,n,wire,sizeof(wire)));
    sack.sack_flags=LTV_SACK_FLAG_VOLATILE_OK|LTV_SACK_FLAG_CONTINUE|LTV_SACK_FLAG_DURABLE_TVBOX;
    n=ltv_encode_sack(&sack,body,sizeof(body));
    CHECK(!ltv_v4_session_seal(&b,body,n,wire,sizeof(wire)));
    sack.sack_flags=LTV_SACK_FLAG_VOLATILE_OK|LTV_SACK_FLAG_CONTINUE;
    sack.auth_mac_tag=1;
    n=ltv_encode_sack(&sack,body,sizeof(body));
    CHECK(!ltv_v4_session_seal(&b,body,n,wire,sizeof(wire)));
    sack.auth_mac_tag=0; sack.responder_id=1;
    n=ltv_encode_sack(&sack,body,sizeof(body));
    CHECK(!ltv_v4_session_seal(&b,body,n,wire,sizeof(wire)));
    /* Even a MAC-valid forbidden body must not advance RX or release data. */
    body[1]=0x45;
    uint32_t ctr; uint8_t tag[16];
    CHECK(ltv_auth_seal(&b,body,n,&ctr,tag));
    memcpy(wire,body,n);
    wire[n]=(uint8_t)(ctr>>24); wire[n+1]=(uint8_t)(ctr>>16);
    wire[n+2]=(uint8_t)(ctr>>8); wire[n+3]=(uint8_t)ctr;
    memcpy(wire+n+4,tag,16);
    CHECK(!ltv_v4_session_open(&a,wire,n+20u,out,sizeof(out)) && a.rx_highest==1u);
    ltv_auth_session_reset(&a);
    CHECK(!ltv_v4_session_open(&a,wire,n+20u,out,sizeof(out)));
    puts("[PASS] V4 session envelope: known answer, DATA boundary, SACK/EMPTY_TURN, tamper, replay, direction, session and custody");
}
