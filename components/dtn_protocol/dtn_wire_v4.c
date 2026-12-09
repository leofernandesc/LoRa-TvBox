#include "dtn_wire_v4.h"
#include "dtn_fragment_v4.h"
#include <string.h>

_Static_assert(LTV_DTN_V4_MAX_DATA_PAYLOAD == 220u, "unexpected V4 DATA limit");
_Static_assert(LTV_DTN_V4_MAX_BODY <= LTV_AUTH_BODY_MAX, "auth body too large");

static void put32(uint8_t *p, uint32_t n)
{
    p[0]=(uint8_t)(n>>24); p[1]=(uint8_t)(n>>16);
    p[2]=(uint8_t)(n>>8); p[3]=(uint8_t)n;
}

static uint32_t get32(const uint8_t *p)
{
    return ((uint32_t)p[0]<<24) | ((uint32_t)p[1]<<16) |
           ((uint32_t)p[2]<<8) | (uint32_t)p[3];
}

/* Pure structural validation; never dispatch or change state here.
 * Direction is bound to the session keys; forwarded DATA origin is not
 * necessarily the physical sender. SACK responder_id is the sender. */
static bool valid_body(const ltv_auth_session_t *s, const uint8_t *p,
                       size_t n, bool tx)
{
    if (!s || s->phase != LTV_AUTH_ACTIVE || !s->session_id ||
        !s->initiator_id || !s->responder_id ||
        s->initiator_id == s->responder_id || !p ||
        n < 5u || n > LTV_DTN_V4_MAX_BODY) return false;
    switch (ltv_wire_peek_type(p,n)) {
    case LTV_PKT_DATA_BURST: {
        ltv_data_burst_frame_t f;
        return ltv_decode_data_burst(p,n,&f) &&
               f.session_id == s->session_id &&
               f.payload_len <= LTV_DTN_V4_MAX_DATA_PAYLOAD;
    }
    case LTV_V4_PKT_DATA_PIECE: {
        ltv_data_burst_frame_t f; uint8_t total, part;
        return ltv_v4_piece_decode(p,n,&f,&total,&part) && f.session_id==s->session_id;
    }
    case LTV_PKT_EMPTY_TURN: {
        uint16_t sid; uint8_t burst;
        return ltv_decode_empty_turn(p,n,&sid,&burst) && sid == s->session_id;
    }
    case LTV_PKT_SACK: {
        ltv_sack_frame_t f;
        if (!ltv_decode_sack(p,n,&f)) return false;
        const uint8_t allowed = LTV_SACK_FLAG_VOLATILE_OK |
            LTV_SACK_FLAG_TURN_HANDOFF | LTV_SACK_FLAG_SESSION_COMPLETE |
            LTV_SACK_FLAG_CONTINUE;
        const uint8_t turn = f.sack_flags & (uint8_t)~LTV_SACK_FLAG_VOLATILE_OK;
        const uint16_t sender = (tx == s->initiator) ?
            s->initiator_id : s->responder_id;
        return f.session_id == s->session_id && f.responder_id == sender &&
            f.auth_mac_tag == 0u && (f.sack_flags & LTV_SACK_FLAG_VOLATILE_OK) &&
            !(f.sack_flags & (uint8_t)~allowed) &&
            (turn == LTV_SACK_FLAG_TURN_HANDOFF ||
             turn == LTV_SACK_FLAG_SESSION_COMPLETE ||
             turn == LTV_SACK_FLAG_CONTINUE);
    }
    default: return false;
    }
}

size_t ltv_v4_session_seal(ltv_auth_session_t *s, const uint8_t *body,
                           size_t len, uint8_t *out, size_t cap)
{
    if (!out || !valid_body(s,body,len,true) ||
        cap < len + LTV_DTN_V4_TRAILER_BYTES) return 0u;
    uint8_t tmp[LTV_LORA_MAX_PAYLOAD_BYTES];
    memcpy(tmp,body,len);
    tmp[1]=(uint8_t)((LTV_DTN_V4_VERSION<<4) | (tmp[1]&0x0fu));
    uint32_t counter;
    if (!ltv_auth_seal(s,tmp,len,&counter,tmp+len+4u)) return 0u;
    put32(tmp+len,counter);
    memcpy(out,tmp,len+LTV_DTN_V4_TRAILER_BYTES);
    return len+LTV_DTN_V4_TRAILER_BYTES;
}

size_t ltv_v4_session_open(ltv_auth_session_t *s, const uint8_t *in,
                           size_t len, uint8_t *body, size_t cap)
{
    if (!s || !in || !body || len < 5u+LTV_DTN_V4_TRAILER_BYTES ||
        len > LTV_LORA_MAX_PAYLOAD_BYTES || in[0] != LTV_DTN_MAGIC ||
        (in[1]>>4) != LTV_DTN_V4_VERSION) return 0u;
    const size_t n=len-LTV_DTN_V4_TRAILER_BYTES;
    if (cap < n) return 0u;
    uint8_t tmp[LTV_DTN_V4_MAX_BODY];
    memcpy(tmp,in,n);
    tmp[1]=(uint8_t)((LTV_DTN_VERSION<<4) | (tmp[1]&0x0fu));
    if (!valid_body(s,tmp,n,false)) return 0u;
    /* Verify original V4 bytes, not translated V3 layout. No caller-visible
     * data is released before successful MAC and replay validation. */
    if (!ltv_auth_open(s,get32(in+n),in,n,in+n+4u)) return 0u;
    memcpy(body,tmp,n);
    return n;
}
