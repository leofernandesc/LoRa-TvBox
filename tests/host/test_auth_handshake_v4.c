#include "dtn_handshake_v4.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(c) do {if(!(c)){fprintf(stderr,"[FAIL] handshake V4 %d: %s\n",__LINE__,#c);exit(1);}}while(0)

void test_auth_handshake_v4(void)
{
    ltv_v4_hs_t a={0},b={0},reboot={0};
    uint8_t key[32],wrong[32],ni[16],nr[16],fresh[16],o[255],ac[255],c[255],ack[255],tmp[255],bad[255];
    for(unsigned i=0;i<32u;i++) key[i]=(uint8_t)i;
    memcpy(wrong,key,32); wrong[0]^=1;
    for(unsigned i=0;i<16u;i++){ni[i]=(uint8_t)(i+1u);nr[i]=(uint8_t)(i+17u);fresh[i]=(uint8_t)(i+33u);}
    ltv_handshake_frame_t offer={.pkt_type=LTV_PKT_HS_OFFER,.src_id=1,.dst_id=2,.session_id=0xf007,
        .capabilities=1,.negotiated_sf=7,.negotiated_bw_khz=125,.negotiated_cr_denom=5,.max_burst_packets=8};
    ltv_handshake_frame_t accept=offer,peer;
    accept.pkt_type=LTV_PKT_HS_ACCEPT;accept.src_id=2;accept.dst_id=1;
    const uint8_t ot[16]={0x49,0xae,0x3d,0x9f,0xa3,0xaa,0x1f,0xb3,0x86,0x20,0x13,0x2c,0x71,0x71,0x41,0xca};
    const uint8_t at[16]={0xb9,0xbf,0x93,0xcf,0xfe,0x07,0x48,0xb1,0x3f,0xd7,0x87,0x7e,0x82,0x81,0xe2,0xa0};
    const uint8_t ct[16]={0xf6,0x4a,0xb7,0x9d,0x41,0x79,0xc7,0x56,0x4d,0x81,0x2e,0xb0,0x4d,0x9a,0x55,0xb7};
    const uint8_t dt[16]={0x24,0x34,0xac,0x6a,0xf2,0x4b,0x4c,0xc4,0x03,0x65,0xbe,0x00,0x13,0xd2,0x52,0x86};
    CHECK(!ltv_v4_hs_begin(&a,key,&offer,ni,o,126));
    size_t on=ltv_v4_hs_begin(&a,key,&offer,ni,o,sizeof(o));
    CHECK(on==127 && !memcmp(o+on-16,ot,16) && !ltv_wire_peek_type(o,on));
    CHECK(!ltv_v4_hs_session(&a) && !ltv_v4_hs_peer(&a,&peer));
    CHECK(ltv_v4_hs_repeat(&a,tmp,sizeof(tmp))==on && !memcmp(tmp,o,on));
    CHECK(ltv_v4_hs_verify_offer(key,o,on,&peer) && peer.src_id==1 && peer.dst_id==2);
    CHECK(!ltv_v4_hs_verify_offer(wrong,o,on,&peer));
    CHECK(!ltv_v4_hs_verify_offer(key,o,on-1,&peer));
    CHECK(!ltv_v4_hs_reply(&b,wrong,o,on,&accept,nr,ac,sizeof(ac)));
    for(size_t i=0;i<on;i++){
        memcpy(bad,o,on);bad[i]^=1;
        CHECK(!ltv_v4_hs_verify_offer(key,bad,on,&peer));
        CHECK(!ltv_v4_hs_reply(&b,key,bad,on,&accept,nr,ac,sizeof(ac)) && b.phase==LTV_V4_HS_IDLE);
    }
    size_t an=ltv_v4_hs_reply(&b,key,o,on,&accept,nr,ac,sizeof(ac));
    CHECK(an==127 && !memcmp(ac+an-16,at,16));
    CHECK(!ltv_v4_hs_session(&b));
    CHECK(ltv_v4_hs_reply(&b,key,o,on,&accept,fresh,tmp,sizeof(tmp))==an && !memcmp(ac,tmp,an));
    for(size_t i=0;i<an;i++){
        memcpy(bad,ac,an);bad[i]^=1;
        CHECK(!ltv_v4_hs_accept(&a,key,bad,an,c,sizeof(c)) && a.phase==LTV_V4_HS_WAIT_ACCEPT);
    }
    CHECK(!ltv_v4_hs_accept(&a,wrong,ac,an,c,sizeof(c)));
    size_t cn=ltv_v4_hs_accept(&a,key,ac,an,c,sizeof(c));
    CHECK(cn==40 && !memcmp(c+cn-16,ct,16));
    CHECK(!ltv_v4_hs_session(&a) && !ltv_v4_hs_peer(&a,&peer));
    CHECK(ltv_v4_hs_accept(&a,key,ac,an,tmp,sizeof(tmp))==cn && !memcmp(c,tmp,cn));
    for(size_t i=0;i<cn;i++){
        memcpy(bad,c,cn);bad[i]^=1;
        CHECK(!ltv_v4_hs_confirm(&b,bad,cn,ack,sizeof(ack)) && b.phase==LTV_V4_HS_WAIT_CONFIRM);
    }
    size_t dn=ltv_v4_hs_confirm(&b,c,cn,ack,sizeof(ack));
    CHECK(dn==24 && !memcmp(ack+dn-16,dt,16));
    CHECK(ltv_v4_hs_session(&b) && !ltv_v4_hs_session(&a));
    /* ACK lost: repeat exact CONFIRM, recover ACK without resetting counters. */
    CHECK(ltv_v4_hs_repeat(&a,tmp,sizeof(tmp))==cn && !memcmp(tmp,c,cn));
    CHECK(ltv_v4_hs_confirm(&b,tmp,cn,bad,sizeof(bad))==dn && !memcmp(ack,bad,dn));
    for(size_t i=0;i<dn;i++){
        memcpy(bad,ack,dn);bad[i]^=1;
        CHECK(!ltv_v4_hs_finish(&a,bad,dn) && a.phase==LTV_V4_HS_WAIT_ACK);
    }
    CHECK(ltv_v4_hs_finish(&a,ack,dn) && !ltv_v4_hs_finish(&a,ack,dn));
    CHECK(ltv_v4_hs_peer(&a,&peer) && peer.src_id==2);
    CHECK(ltv_v4_hs_peer(&b,&peer) && peer.src_id==1);
    uint8_t payload[255],wire[255];size_t n=ltv_encode_empty_turn(0xf007,1,payload,sizeof(payload));
    CHECK(ltv_v4_session_seal(ltv_v4_hs_session(&a),payload,n,wire,sizeof(wire))==25u);
    CHECK(ltv_v4_session_open(ltv_v4_hs_session(&b),wire,25u,tmp,sizeof(tmp))==n);
    CHECK(ltv_v4_hs_confirm(&b,c,cn,tmp,sizeof(tmp))==dn && b.auth.rx_highest==1u);
    CHECK(ltv_v4_hs_reply(&reboot,key,o,on,&accept,fresh,tmp,sizeof(tmp))==an);
    CHECK(!ltv_v4_hs_confirm(&reboot,c,cn,tmp,sizeof(tmp)));
    ltv_v4_hs_reset(&a);ltv_v4_hs_reset(&b);
    offer.inventory.watermark_count=12;accept.inventory.watermark_count=12;
    for(unsigned i=0;i<12;i++){offer.inventory.watermarks[i].origin_id=(uint16_t)(i+1);offer.inventory.watermarks[i].contig_seq=123u+i;}
    CHECK(ltv_v4_hs_begin(&a,key,&offer,fresh,o,sizeof(o))==199u);
    CHECK(ltv_v4_hs_reply(&b,key,o,199,&accept,nr,ac,sizeof(ac))==199u);
    CHECK(!ltv_v4_hs_accept(&a,key,ac,198,c,sizeof(c)));
    CHECK(ltv_v4_hs_accept(&a,key,ac,199,c,sizeof(c))==40u);
    CHECK(ltv_v4_hs_confirm(&b,c,40,ack,sizeof(ack))==24u);
    CHECK(ltv_v4_hs_finish(&a,ack,24));
    puts("[PASS] V4 authenticated handshake: independent vectors, full transcript, lost ACK, retries, replay, MTU and DATA gate");
}
