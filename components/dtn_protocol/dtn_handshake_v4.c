#include "dtn_handshake_v4.h"
#include <string.h>

_Static_assert(LTV_V4_HS_NEG_MAX==199u,"handshake size");
_Static_assert(LTV_V4_HS_NEG_MAX<=LTV_LORA_MAX_PAYLOAD_BYTES,"handshake MTU");

static void put16(uint8_t *p,size_t n) { p[0]=(uint8_t)(n>>8); p[1]=(uint8_t)n; }
static bool same(const uint8_t *a,size_t n,const uint8_t *b,size_t m)
{ return a && b && n==m && memcmp(a,b,n)==0; }
static size_t copy_out(const uint8_t *p,size_t n,uint8_t *out,size_t cap)
{ if (!out || cap<n) return 0; memcpy(out,p,n); return n; }

static bool params(const ltv_handshake_frame_t *f,uint8_t t)
{
    return f && f->pkt_type==t &&
        f->inventory.watermark_count<=LTV_DTN_MAX_WATERMARKS &&
        (f->negotiated_bw_khz==125u || f->negotiated_bw_khz==250u || f->negotiated_bw_khz==500u) &&
        !(f->capabilities & (uint8_t)~(LTV_CAP_BW500_FAST|LTV_CAP_ADR_DYNAMIC|
                                     LTV_CAP_FRAG_SUPPORT|LTV_CAP_TVBOX_STORAGE));
}

static size_t encode_neg(const ltv_handshake_frame_t *f,uint8_t t,uint8_t *p)
{
    ltv_handshake_frame_t check;
    if (!params(f,t)) return 0;
    size_t n=ltv_encode_handshake(f,p,LTV_V4_HS_NEG_MAX-48u);
    if (!n || !ltv_decode_handshake(p,n,&check)) return 0;
    p[1]=(uint8_t)((LTV_DTN_V4_VERSION<<4)|t);
    return n;
}

static bool parse_neg(const uint8_t *p,size_t n,uint8_t t,ltv_handshake_frame_t *f)
{
    uint8_t tmp[LTV_V4_HS_NEG_MAX-48u], canonical[LTV_V4_HS_NEG_MAX];
    if (!p || !f || n<127u || n>LTV_V4_HS_NEG_MAX ||
        p[0]!=LTV_DTN_MAGIC || p[1]!=((LTV_DTN_V4_VERSION<<4)|t)) return false;
    size_t b=n-48u;
    memcpy(tmp,p,b); tmp[1]=(uint8_t)((LTV_DTN_VERSION<<4)|t);
    return ltv_decode_handshake(tmp,b,f) && encode_neg(f,t,canonical)==b &&
        memcmp(p,canonical,b)==0;
}

/* ASCII label without NUL, then three BE16-length-prefixed byte strings.
 * All prior wire messages include their tags. Last segment excludes own tag. */
static size_t transcript(uint8_t *buf,const char *label,
    const uint8_t *a,size_t an,const uint8_t *b,size_t bn,const uint8_t *c,size_t cn)
{
    size_t n=strlen(label); memcpy(buf,label,n);
    put16(buf+n,an); n+=2; if(an) {memcpy(buf+n,a,an); n+=an;}
    put16(buf+n,bn); n+=2; if(bn) {memcpy(buf+n,b,bn); n+=bn;}
    put16(buf+n,cn); n+=2; if(cn) {memcpy(buf+n,c,cn); n+=cn;}
    return n;
}
static bool tag(const uint8_t key[32],const char *label,
    const uint8_t *a,size_t an,const uint8_t *b,size_t bn,
    const uint8_t *c,size_t cn,uint8_t out[16])
{
    uint8_t buf[3u*LTV_V4_HS_NEG_MAX+32u];
    size_t n=transcript(buf,label,a,an,b,bn,c,cn);
    return ltv_auth_tag(key,buf,n,out);
}
static bool verify(const uint8_t key[32],const char *label,
    const uint8_t *a,size_t an,const uint8_t *b,size_t bn,
    const uint8_t *p,size_t n)
{
    if (n<16u) return false;
    uint8_t buf[3u*LTV_V4_HS_NEG_MAX+32u];
    size_t m=transcript(buf,label,a,an,b,bn,p,n-16u);
    return ltv_auth_verify(key,buf,m,p+n-16u);
}

static void control(uint8_t *p,uint8_t t,uint16_t src,uint16_t dst,uint16_t sid)
{
    p[0]=LTV_DTN_MAGIC; p[1]=(uint8_t)((LTV_DTN_V4_VERSION<<4)|t);
    put16(p+2,src); put16(p+4,dst); put16(p+6,sid);
}

void ltv_v4_hs_reset(ltv_v4_hs_t *h)
{
    if(h) { ltv_auth_session_reset(&h->auth); memset(h,0,sizeof(*h)); }
}

size_t ltv_v4_hs_begin(ltv_v4_hs_t *h,const uint8_t key[32],
    const ltv_handshake_frame_t *offer,const uint8_t nonce[16],uint8_t *out,size_t cap)
{
    uint8_t p[LTV_V4_HS_NEG_MAX];
    if(!h || h->phase!=LTV_V4_HS_IDLE || !out || !nonce) return 0;
    size_t b=encode_neg(offer,LTV_PKT_HS_OFFER,p);
    if(!b || cap<b+48u) return 0;
    memcpy(p+b,nonce,16);
    if(!ltv_auth_begin(&h->auth,key,offer->src_id,offer->dst_id,offer->session_id,nonce,p+b+16u) ||
       !tag(key,"LTV4-HS-OFFER",NULL,0,NULL,0,p,b+32u,p+b+32u)) {
        ltv_v4_hs_reset(h); return 0;
    }
    h->offer_len=b+48u; memcpy(h->offer,p,h->offer_len);
    h->phase=LTV_V4_HS_WAIT_ACCEPT;
    return copy_out(h->offer,h->offer_len,out,cap);
}

bool ltv_v4_hs_verify_offer(const uint8_t key[32],const uint8_t *in,size_t len,
                            ltv_handshake_frame_t *peer)
{
    ltv_handshake_frame_t f;
    if(!peer || !parse_neg(in,len,LTV_PKT_HS_OFFER,&f) ||
       !verify(key,"LTV4-HS-OFFER",NULL,0,NULL,0,in,len) ||
       !ltv_auth_verify_offer(key,f.src_id,f.dst_id,f.session_id,in+len-48u,in+len-32u))
        return false;
    *peer=f;return true;
}
size_t ltv_v4_hs_reply(ltv_v4_hs_t *h,const uint8_t key[32],
    const uint8_t *in,size_t len,const ltv_handshake_frame_t *accept,
    const uint8_t nonce[16],uint8_t *out,size_t cap)
{
    if(!h || !out) return 0;
    if(h->phase==LTV_V4_HS_WAIT_CONFIRM)
        return same(in,len,h->offer,h->offer_len)?copy_out(h->accept,h->accept_len,out,cap):0;
    if(h->phase!=LTV_V4_HS_IDLE || !nonce) return 0;
    ltv_handshake_frame_t peer;
    uint8_t p[LTV_V4_HS_NEG_MAX];
    if(!parse_neg(in,len,LTV_PKT_HS_OFFER,&peer) ||
       !accept || accept->src_id!=peer.dst_id || accept->dst_id!=peer.src_id ||
       accept->session_id!=peer.session_id ||
       !verify(key,"LTV4-HS-OFFER",NULL,0,NULL,0,in,len)) return 0;
    size_t b=encode_neg(accept,LTV_PKT_HS_ACCEPT,p);
    if(!b || cap<b+48u) return 0;
    memcpy(p+b,nonce,16);
    if(!ltv_auth_reply(&h->auth,key,peer.src_id,peer.dst_id,peer.session_id,
                       in+len-48u,in+len-32u,nonce,p+b+16u) ||
       !tag(key,"LTV4-HS-ACCEPT",in,len,NULL,0,p,b+32u,p+b+32u)) {
        ltv_v4_hs_reset(h); return 0;
    }
    h->offer_len=len; memcpy(h->offer,in,len);
    h->accept_len=b+48u; memcpy(h->accept,p,h->accept_len);
    h->phase=LTV_V4_HS_WAIT_CONFIRM;
    return copy_out(h->accept,h->accept_len,out,cap);
}

size_t ltv_v4_hs_accept(ltv_v4_hs_t *h,const uint8_t key[32],
    const uint8_t *in,size_t len,uint8_t *out,size_t cap)
{
    if(!h || !out || cap<LTV_V4_HS_CONFIRM_BYTES) return 0;
    if(h->phase==LTV_V4_HS_WAIT_ACK)
        return same(in,len,h->accept,h->accept_len)?copy_out(h->confirm,sizeof(h->confirm),out,cap):0;
    if(h->phase!=LTV_V4_HS_WAIT_ACCEPT) return 0;
    ltv_handshake_frame_t peer;
    uint8_t p[LTV_V4_HS_CONFIRM_BYTES];
    if(!parse_neg(in,len,LTV_PKT_HS_ACCEPT,&peer) ||
       peer.src_id!=h->auth.responder_id || peer.dst_id!=h->auth.initiator_id ||
       peer.session_id!=h->auth.session_id ||
       !verify(key,"LTV4-HS-OFFER",NULL,0,NULL,0,h->offer,h->offer_len) ||
       !verify(key,"LTV4-HS-ACCEPT",h->offer,h->offer_len,NULL,0,in,len)) return 0;
    control(p,LTV_V4_PKT_CONFIRM,peer.dst_id,peer.src_id,peer.session_id);
    if(!ltv_auth_accept(&h->auth,key,in+len-48u,in+len-32u,p+8)) return 0;
    if(!tag(h->auth.tx_key,"LTV4-HS-CONFIRM",h->offer,h->offer_len,in,len,p,24u,p+24u)) {
        ltv_v4_hs_reset(h); return 0;
    }
    h->accept_len=len; memcpy(h->accept,in,len); memcpy(h->confirm,p,sizeof(p));
    h->phase=LTV_V4_HS_WAIT_ACK;
    return copy_out(h->confirm,sizeof(h->confirm),out,cap);
}

size_t ltv_v4_hs_confirm(ltv_v4_hs_t *h,const uint8_t *in,size_t len,
    uint8_t *out,size_t cap)
{
    if(!h || !out || cap<LTV_V4_HS_ACK_BYTES) return 0;
    if(h->phase==LTV_V4_HS_READY && !h->auth.initiator)
        return same(in,len,h->confirm,sizeof(h->confirm))?copy_out(h->ack,sizeof(h->ack),out,cap):0;
    if(h->phase!=LTV_V4_HS_WAIT_CONFIRM || !in || len!=LTV_V4_HS_CONFIRM_BYTES) return 0;
    uint8_t header[8], p[LTV_V4_HS_ACK_BYTES];
    control(header,LTV_V4_PKT_CONFIRM,h->auth.initiator_id,h->auth.responder_id,h->auth.session_id);
    if(memcmp(in,header,8)!=0 ||
       !verify(h->auth.rx_key,"LTV4-HS-CONFIRM",h->offer,h->offer_len,h->accept,h->accept_len,in,len)) return 0;
    control(p,LTV_V4_PKT_CONFIRM_ACK,h->auth.responder_id,h->auth.initiator_id,h->auth.session_id);
    if(!tag(h->auth.tx_key,"LTV4-HS-ACK",h->offer,h->offer_len,h->accept,h->accept_len,p,8u,p+8u) ||
       !ltv_auth_confirm(&h->auth,in+8u)) return 0;
    memcpy(h->confirm,in,len); memcpy(h->ack,p,sizeof(p));
    h->phase=LTV_V4_HS_READY;
    return copy_out(h->ack,sizeof(h->ack),out,cap);
}

bool ltv_v4_hs_finish(ltv_v4_hs_t *h,const uint8_t *in,size_t len)
{
    if(!h || h->phase!=LTV_V4_HS_WAIT_ACK || !in || len!=LTV_V4_HS_ACK_BYTES) return false;
    uint8_t header[8];
    control(header,LTV_V4_PKT_CONFIRM_ACK,h->auth.responder_id,h->auth.initiator_id,h->auth.session_id);
    if(memcmp(in,header,8)!=0 ||
       !verify(h->auth.rx_key,"LTV4-HS-ACK",h->offer,h->offer_len,h->accept,h->accept_len,in,len)) return false;
    memcpy(h->ack,in,len); h->phase=LTV_V4_HS_READY; return true;
}

size_t ltv_v4_hs_repeat(const ltv_v4_hs_t *h,uint8_t *out,size_t cap)
{
    if(!h) return 0;
    switch(h->phase) {
    case LTV_V4_HS_WAIT_ACCEPT: return copy_out(h->offer,h->offer_len,out,cap);
    case LTV_V4_HS_WAIT_CONFIRM: return copy_out(h->accept,h->accept_len,out,cap);
    case LTV_V4_HS_WAIT_ACK: return copy_out(h->confirm,sizeof(h->confirm),out,cap);
    case LTV_V4_HS_READY: return h->auth.initiator?0:copy_out(h->ack,sizeof(h->ack),out,cap);
    default: return 0;
    }
}
bool ltv_v4_hs_peer(const ltv_v4_hs_t *h,ltv_handshake_frame_t *out)
{
    if(!h || h->phase!=LTV_V4_HS_READY || !out) return false;
    return h->auth.initiator?parse_neg(h->accept,h->accept_len,LTV_PKT_HS_ACCEPT,out):
                            parse_neg(h->offer,h->offer_len,LTV_PKT_HS_OFFER,out);
}
bool ltv_v4_hs_negotiated(const ltv_v4_hs_t *h,ltv_handshake_frame_t *out)
{
    return h && h->phase==LTV_V4_HS_READY && out &&
        parse_neg(h->accept,h->accept_len,LTV_PKT_HS_ACCEPT,out);
}
ltv_auth_session_t *ltv_v4_hs_session(ltv_v4_hs_t *h)
{ return h && h->phase==LTV_V4_HS_READY && h->auth.phase==LTV_AUTH_ACTIVE?&h->auth:NULL; }
