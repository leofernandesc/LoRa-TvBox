#include "dtn_burst_v4.h"
#include <string.h>

void ltv_v4_burst_reset(ltv_v4_burst_t *b)
{ if(b) memset(b,0,sizeof(*b)); }

static ltv_auth_session_t *session(const ltv_v4_burst_t *b)
{
    if(!b || !b->hs || !b->store) return NULL;
    ltv_auth_session_t *s=ltv_v4_hs_session(b->hs);
    if(!s || s->session_id!=b->session_id ||
       (s->initiator?s->responder_id:s->initiator_id)!=b->peer_id ||
       (s->initiator?s->initiator_id:s->responder_id)!=b->store->local_node_id ||
       memcmp(b->nonces,s->initiator_nonce,16) ||
       memcmp(b->nonces+16,s->responder_nonce,16)) return NULL;
    return s;
}

bool ltv_v4_burst_bind(ltv_v4_burst_t *b,ltv_v4_hs_t *hs,ltv_bundle_store_t *store)
{
    if(!b || b->hs || !store) return false;
    ltv_auth_session_t *s=ltv_v4_hs_session(hs);
    ltv_handshake_frame_t peer,neg;
    if(!s || !ltv_v4_hs_peer(hs,&peer) || !ltv_v4_hs_negotiated(hs,&neg) ||
       !neg.max_burst_packets || neg.max_burst_packets>LTV_DTN_MAX_BURST_SLOTS ||
       neg.max_burst_packets>peer.max_burst_packets ||
       (s->initiator?s->initiator_id:s->responder_id)!=store->local_node_id) return false;
    ltv_v4_burst_reset(b);
    b->hs=hs;b->store=store;b->peer_id=peer.src_id;b->session_id=s->session_id;
    b->max_slots=neg.max_burst_packets;b->peer_inventory=peer.inventory;
    memcpy(b->nonces,s->initiator_nonce,16);memcpy(b->nonces+16,s->responder_nonce,16);
    /* Volatile hints never survive an encounter. */
    for(size_t i=0;i<LTV_STORE_MAX_ITEMS;i++) store->items[i].last_acked_peer=0;
    return true;
}

bool ltv_v4_burst_tx_begin(ltv_v4_burst_t *b)
{
    if(!session(b) || b->phase!=LTV_V4_BURST_IDLE || b->tx_id==UINT8_MAX) return false;
    memset(&b->work,0,sizeof(b->work));
    b->count=ltv_store_plan_burst(b->store,b->peer_id,&b->peer_inventory,b->max_slots,b->work.tx.indices);
    b->cursor=0;b->part=0;b->tx_empty_sent=false;
    for(size_t k=0;k<b->count;k++){
        const ltv_store_item_t *it=&b->store->items[b->work.tx.indices[k]];
        ltv_data_burst_frame_t *f=&b->work.tx.records[k];
        f->session_id=b->session_id;f->burst_id=(uint8_t)(b->tx_id+1u);
        f->slot_idx=(uint8_t)k;f->end_of_burst=(k+1u==b->count);
        f->priority=it->priority;f->origin_id=it->origin_id;f->bundle_seq=it->bundle_seq;
        f->frag_idx=it->frag_idx;f->frag_total=it->frag_total;f->payload_len=it->payload_len;
        if(f->payload_len>LTV_DTN_MAX_DATA_PAYLOAD) return false;
        memcpy(f->payload,it->payload,f->payload_len);
        if(!ltv_v4_record_parts(f)) return false;
    }
    b->tx_id++;b->phase=LTV_V4_BURST_TX;return true;
}

bool ltv_v4_burst_tx_done(const ltv_v4_burst_t *b)
{ return session(b) && b->phase==LTV_V4_BURST_TX &&
         (b->count?b->cursor==b->count:b->tx_empty_sent); }

size_t ltv_v4_burst_tx_next(ltv_v4_burst_t *b,uint8_t *out,size_t cap)
{
    ltv_auth_session_t *s=session(b);
    if(!s || b->phase!=LTV_V4_BURST_TX || ltv_v4_burst_tx_done(b)) return 0;
    if(!b->count){
        uint8_t body[5];size_t n=ltv_encode_empty_turn(b->session_id,b->tx_id,body,sizeof(body));
        size_t w=n?ltv_v4_session_seal(s,body,n,out,cap):0;
        if(w) b->tx_empty_sent=true;
        return w;
    }
    const ltv_data_burst_frame_t *f=&b->work.tx.records[b->cursor];
    size_t w=ltv_v4_record_seal(s,f,b->part,out,cap);
    if(w && ++b->part==ltv_v4_record_parts(f)){b->part=0;b->cursor++;}
    return w;
}

static bool matches(const ltv_store_item_t *it,const ltv_data_burst_frame_t *f)
{
    return it->valid && !it->delivered_to_gateway && it->origin_id==f->origin_id &&
        it->bundle_seq==f->bundle_seq && it->frag_idx==f->frag_idx &&
        it->frag_total==f->frag_total && it->priority==f->priority &&
        it->payload_len==f->payload_len && !memcmp(it->payload,f->payload,f->payload_len);
}

bool ltv_v4_burst_tx_sack(ltv_v4_burst_t *b,const uint8_t *wire,size_t len,uint8_t *flags)
{
    if(!flags || !ltv_v4_burst_tx_done(b) || !wire || len<2u ||
       (wire[1]&0x0fu)!=LTV_PKT_SACK) return false;
    uint8_t body[LTV_DTN_V4_MAX_BODY];ltv_sack_frame_t f;
    size_t n=ltv_v4_session_open(session(b),wire,len,body,sizeof(body));
    uint32_t allowed=b->count==32u?UINT32_MAX:((1u<<b->count)-1u);
    if(!n || !ltv_decode_sack(body,n,&f) || f.burst_id!=b->tx_id ||
       f.responder_id!=b->peer_id || (f.rx_bitmap & ~allowed)) return false;
    for(size_t k=0;k<b->count;k++) if(f.rx_bitmap&(1u<<k)){
        if(!matches(&b->store->items[b->work.tx.indices[k]],&b->work.tx.records[k])) return false;
    }
    for(size_t k=0;k<b->count;k++) if(f.rx_bitmap&(1u<<k))
        b->store->items[b->work.tx.indices[k]].last_acked_peer=b->peer_id;
    *flags=f.sack_flags;b->phase=LTV_V4_BURST_IDLE;return true;
}

bool ltv_v4_burst_rx_begin(ltv_v4_burst_t *b)
{
    if(!session(b) || b->phase!=LTV_V4_BURST_IDLE || b->rx_id==UINT8_MAX) return false;
    memset(&b->work,0,sizeof(b->work));b->rx_seen=0;b->rx_bitmap=0;
    b->rx_empty=false;b->rx_end=false;b->rx_end_slot=0;
    b->rx_id++;b->phase=LTV_V4_BURST_RX;return true;
}

bool ltv_v4_burst_rx_ingest(ltv_v4_burst_t *b,const uint8_t *wire,size_t len)
{
    ltv_auth_session_t *s=session(b);
    if(!s || b->phase!=LTV_V4_BURST_RX || !wire || len<2u) return false;
    uint8_t type=wire[1]&0x0fu;
    if(type!=LTV_PKT_EMPTY_TURN && type!=LTV_PKT_DATA_BURST && type!=LTV_V4_PKT_DATA_PIECE) return false;
    uint8_t body[LTV_DTN_V4_MAX_BODY];
    size_t n=ltv_v4_session_open(s,wire,len,body,sizeof(body));
    if(!n) return false;
    if(type==LTV_PKT_EMPTY_TURN){
        uint16_t sid;uint8_t burst;
        if(b->rx_seen || !ltv_decode_empty_turn(body,n,&sid,&burst) || burst!=b->rx_id) return false;
        b->rx_empty=true;b->rx_end=true;return true;
    }
    ltv_data_burst_frame_t f,record;uint8_t total,part;
    if(b->rx_empty || !(type==LTV_PKT_DATA_BURST?ltv_decode_data_burst(body,n,&f):
        ltv_v4_piece_decode(body,n,&f,&total,&part)) ||
        f.burst_id!=b->rx_id || f.slot_idx>=b->max_slots) return false;
    uint32_t bit=1u<<f.slot_idx;
    uint32_t through=f.slot_idx==31u?UINT32_MAX:((1u<<(f.slot_idx+1u))-1u);
    if((b->rx_end && (f.slot_idx>b->rx_end_slot ||
        (f.end_of_burst && f.slot_idx!=b->rx_end_slot))) ||
       (f.end_of_burst && (b->rx_seen & ~through))) return false;
    ltv_v4_record_result_t r=ltv_v4_record_accept_body(&b->work.rx[f.slot_idx],body,n,&record);
    if(r==LTV_V4_RECORD_REJECT) return false;
    b->rx_seen|=bit;
    if(f.end_of_burst){b->rx_end=true;b->rx_end_slot=f.slot_idx;}
    if(r==LTV_V4_RECORD_COMPLETE && !(b->rx_bitmap&bit) &&
       ltv_store_ingest_burst_frame(b->store,&record,0u,NULL,NULL)){
        b->rx_bitmap|=bit;
        ltv_inventory_add_item(&b->peer_inventory,record.origin_id,record.bundle_seq,record.frag_idx);
    }
    return true;
}

bool ltv_v4_burst_rx_end_seen(const ltv_v4_burst_t *b)
{ return session(b) && b->phase==LTV_V4_BURST_RX && b->rx_end; }

size_t ltv_v4_burst_rx_sack(ltv_v4_burst_t *b,bool timeout,uint8_t turn,
    int16_t rssi,int8_t snr,uint8_t *out,size_t cap)
{
    ltv_auth_session_t *s=session(b);
    if(!s || b->phase!=LTV_V4_BURST_RX || (!b->rx_end && !(timeout && b->rx_seen)) ||
       (turn!=LTV_SACK_FLAG_TURN_HANDOFF && turn!=LTV_SACK_FLAG_CONTINUE &&
        turn!=LTV_SACK_FLAG_SESSION_COMPLETE)) return 0;
    ltv_handshake_frame_t neg;
    if(!ltv_v4_hs_negotiated(b->hs,&neg)) return 0;
    ltv_sack_frame_t f={.session_id=b->session_id,.responder_id=b->store->local_node_id,
        .burst_id=b->rx_id,.sack_flags=(uint8_t)(LTV_SACK_FLAG_VOLATILE_OK|turn),
        .rx_bitmap=b->rx_bitmap,.last_rssi_dbm=rssi,.last_snr_db=snr,
        .recommended_sf=neg.negotiated_sf,.recommended_bw_khz=neg.negotiated_bw_khz};
    uint8_t body[21];size_t n=ltv_encode_sack(&f,body,sizeof(body));
    size_t w=n?ltv_v4_session_seal(s,body,n,out,cap):0;
    if(w) b->phase=LTV_V4_BURST_IDLE;
    return w;
}
