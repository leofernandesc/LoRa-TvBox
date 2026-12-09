#include "dtn_fragment_v4.h"
#include <string.h>

_Static_assert(LTV_V4_PIECE_DATA_MAX==218u,"piece capacity");
_Static_assert(LTV_DTN_MAX_DATA_PAYLOAD==240u,"stored record capacity");

void ltv_v4_record_reset(ltv_v4_record_rx_t *rx)
{ if(rx) memset(rx,0,sizeof(*rx)); }

size_t ltv_v4_record_parts(const ltv_data_burst_frame_t *f)
{
    if(!f || !f->session_id || !f->burst_id || !f->origin_id || !f->bundle_seq ||
       f->slot_idx>=LTV_DTN_MAX_BURST_SLOTS || f->priority>LTV_PRIO_LARGE_FRAGMENT ||
       !f->frag_total || f->frag_idx>=f->frag_total ||
       f->payload_len>LTV_DTN_MAX_DATA_PAYLOAD) return 0;
    return f->payload_len>LTV_DTN_V4_MAX_DATA_PAYLOAD?2u:1u;
}

bool ltv_v4_piece_decode(const uint8_t *body,size_t len,
    ltv_data_burst_frame_t *piece,uint8_t *original_len,uint8_t *part)
{
    if(!piece || !original_len || !part || len<LTV_DTN_DATA_HDR_BYTES+3u ||
       len>LTV_DTN_V4_MAX_BODY || ltv_wire_peek_type(body,len)!=LTV_V4_PKT_DATA_PIECE) return false;
    uint8_t tmp[LTV_DTN_V4_MAX_BODY];
    memcpy(tmp,body,len);tmp[1]=(uint8_t)((LTV_DTN_VERSION<<4)|LTV_PKT_DATA_BURST);
    ltv_data_burst_frame_t f;
    if(!ltv_decode_data_burst(tmp,len,&f) || f.payload_len<3u) return false;
    uint8_t total=f.payload[0], idx=f.payload[1];
    if(total<=LTV_DTN_V4_MAX_DATA_PAYLOAD || total>LTV_DTN_MAX_DATA_PAYLOAD ||
       idx>1u || (idx==0u && f.end_of_burst)) return false;
    size_t chunk=idx==0u?LTV_V4_PIECE_DATA_MAX:(size_t)total-LTV_V4_PIECE_DATA_MAX;
    if(f.payload_len!=chunk+LTV_V4_PIECE_META_BYTES) return false;
    memmove(f.payload,f.payload+LTV_V4_PIECE_META_BYTES,chunk);
    memset(f.payload+chunk,0,sizeof(f.payload)-chunk);
    f.payload_len=(uint8_t)chunk;
    *piece=f;*original_len=total;*part=idx;return true;
}

size_t ltv_v4_record_seal(ltv_auth_session_t *s,const ltv_data_burst_frame_t *record,
                          size_t part,uint8_t *out,size_t cap)
{
    size_t count=ltv_v4_record_parts(record);
    if(!count || part>=count) return 0;
    uint8_t body[LTV_LORA_MAX_PAYLOAD_BYTES];
    if(count==1u){
        size_t n=ltv_encode_data_burst(record,body,sizeof(body));
        return n?ltv_v4_session_seal(s,body,n,out,cap):0;
    }
    ltv_data_burst_frame_t f=*record;
    size_t offset=part*LTV_V4_PIECE_DATA_MAX;
    size_t chunk=part==0u?LTV_V4_PIECE_DATA_MAX:(size_t)record->payload_len-offset;
    f.end_of_burst=part==1u && record->end_of_burst;
    f.payload[0]=record->payload_len;f.payload[1]=(uint8_t)part;
    memcpy(f.payload+LTV_V4_PIECE_META_BYTES,record->payload+offset,chunk);
    f.payload_len=(uint8_t)(chunk+LTV_V4_PIECE_META_BYTES);
    size_t n=ltv_encode_data_burst(&f,body,sizeof(body));
    if(!n) return 0;
    body[1]=(uint8_t)((LTV_DTN_VERSION<<4)|LTV_V4_PKT_DATA_PIECE);
    return ltv_v4_session_seal(s,body,n,out,cap);
}

static bool same_identity(const ltv_data_burst_frame_t *a,const ltv_data_burst_frame_t *b)
{
    return a->session_id==b->session_id && a->burst_id==b->burst_id &&
        a->slot_idx==b->slot_idx && a->priority==b->priority &&
        a->origin_id==b->origin_id && a->bundle_seq==b->bundle_seq &&
        a->frag_idx==b->frag_idx && a->frag_total==b->frag_total;
}

ltv_v4_record_result_t ltv_v4_record_accept_body(ltv_v4_record_rx_t *rx,
    const uint8_t *body,size_t len,ltv_data_burst_frame_t *out)
{
    if(!rx || !out) return LTV_V4_RECORD_REJECT;
    ltv_data_burst_frame_t f;
    uint8_t type=ltv_wire_peek_type(body,len),total,part;
    if(type==LTV_PKT_DATA_BURST){
        if(!ltv_decode_data_burst(body,len,&f) || f.payload_len>LTV_DTN_V4_MAX_DATA_PAYLOAD)
            return LTV_V4_RECORD_REJECT;
        if(rx->seen && (rx->split || !same_identity(&rx->record,&f) ||
           rx->record.payload_len!=f.payload_len || rx->record.end_of_burst!=f.end_of_burst ||
           memcmp(rx->record.payload,f.payload,f.payload_len)!=0)) return LTV_V4_RECORD_REJECT;
        rx->record=f;rx->seen=1u;rx->split=false;*out=f;return LTV_V4_RECORD_COMPLETE;
    }
    if(type!=LTV_V4_PKT_DATA_PIECE || !ltv_v4_piece_decode(body,len,&f,&total,&part))
        return LTV_V4_RECORD_REJECT;
    if(rx->seen && (!rx->split || !same_identity(&rx->record,&f) ||
       rx->record.payload_len!=total)) return LTV_V4_RECORD_REJECT;
    uint8_t bit=(uint8_t)(1u<<part);
    size_t offset=(size_t)part*LTV_V4_PIECE_DATA_MAX;
    if(rx->seen & bit){
        if(memcmp(rx->record.payload+offset,f.payload,f.payload_len)!=0 ||
           (part==1u && rx->record.end_of_burst!=f.end_of_burst)) return LTV_V4_RECORD_REJECT;
    }else{
        if(!rx->seen){
            rx->record=f;rx->record.payload_len=total;rx->record.end_of_burst=false;
            memset(rx->record.payload,0,sizeof(rx->record.payload));rx->split=true;
        }
        memcpy(rx->record.payload+offset,f.payload,f.payload_len);
        if(part==1u) rx->record.end_of_burst=f.end_of_burst;
        rx->seen|=bit;
    }
    if(rx->seen!=3u) return LTV_V4_RECORD_PARTIAL;
    *out=rx->record;return LTV_V4_RECORD_COMPLETE;
}

ltv_v4_record_result_t ltv_v4_record_open(ltv_auth_session_t *s,ltv_v4_record_rx_t *rx,
    const uint8_t *wire,size_t len,ltv_data_burst_frame_t *out)
{
    if(!rx || !out) return LTV_V4_RECORD_REJECT;
    uint8_t body[LTV_DTN_V4_MAX_BODY];
    /* Do not consume valid control frames via a record-only entry point. */
    if(!wire || len<2u || ((wire[1]&0x0fu)!=LTV_PKT_DATA_BURST &&
        (wire[1]&0x0fu)!=LTV_V4_PKT_DATA_PIECE)) return LTV_V4_RECORD_REJECT;
    size_t n=ltv_v4_session_open(s,wire,len,body,sizeof(body));
    return n?ltv_v4_record_accept_body(rx,body,n,out):LTV_V4_RECORD_REJECT;
}
