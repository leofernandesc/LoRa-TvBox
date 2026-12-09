#include "dtn_fsm_v4.h"
#include <string.h>

#define GUARD_US 30000ull
#define CAD_BACKOFF_US 150000ull
#define MAX_ATTEMPTS 4u
#define MAX_ROUNDS 6u
#define MAX_SESSION_US 120000000ull

static void wipe(uint8_t *p,size_t n)
{ volatile uint8_t *v=p;while(n--) *v++=0; }
static bool nz(const uint8_t *p,size_t n)
{ uint8_t v=0;for(size_t i=0;i<n;i++) v|=p[i];return v!=0; }
static uint64_t toa(const ltv_v4_node_t *n,size_t bytes)
{ return ltv_lora_time_on_air_us(&n->cfg.fixed_mod,(uint8_t)bytes); }
static uint64_t gap(const ltv_v4_node_t *n)
{ return 1500000ull+toa(n,255u); }
static uint64_t retry(const ltv_v4_node_t *n)
{ return 1500000ull+2u*toa(n,255u); }
/* Timing PRNG is separate from all session nonce generation. */
static uint32_t jitter(ltv_v4_node_t *n,uint32_t max)
{
    uint32_t x=n->timing_rng;
    x^=x<<13;x^=x>>17;x^=x<<5;n->timing_rng=x;
    return x%(max+1u);
}
static void refill_airtime(ltv_v4_node_t *n,uint64_t now)
{
    uint64_t add=(now-n->airtime_refill_at)/LTV_V4_AUTO_AIRTIME_REFILL_DIV;
    if(!add)return;
    uint64_t room=LTV_V4_AUTO_AIRTIME_CAP_US-n->airtime_credit_us;
    n->airtime_credit_us+=add<room?add:room;
    /* Discard excess at the cap, keep sub-unit time otherwise. */
    n->airtime_refill_at=add>=room?now:
        n->airtime_refill_at+add*LTV_V4_AUTO_AIRTIME_REFILL_DIV;
}
static bool receive(ltv_v4_node_t *n)
{
    if(n->radio->start_rx_continuous(n->radio)==LTV_RADIO_OK) return true;
    n->radio_errors++;return false;
}
static void end_encounter(ltv_v4_node_t *n,bool complete)
{
    if(!n || !n->radio || !n->store) return;
    ltv_v4_burst_reset(&n->burst);ltv_v4_hs_reset(&n->hs);
    n->hs_pending=false;n->attempts=0;n->rounds=0;n->session_deadline=0;
    n->deadline=0;n->next_tx=0;n->retry_at=0;
    for(size_t i=0;i<LTV_STORE_MAX_ITEMS;i++) n->store->items[i].last_acked_peer=0;
    n->state=LTV_V4_NODE_IDLE;
    if(!receive(n)){n->state=LTV_V4_NODE_FAULT;(void)n->radio->standby(n->radio);complete=false;}
    if(complete)n->completed_encounters++;
    if(n->peers){
        if(n->peers->active_peer && !ltv_v4_peers_finish(n->peers,n->cfg.peer_id,
            complete?LTV_V4_PEER_AUTHENTICATED:LTV_V4_PEER_FAILED,n->auto_now)){
            n->state=LTV_V4_NODE_FAULT;(void)n->radio->standby(n->radio);
        }
        n->cfg.peer_id=0;
        n->auto_next=n->auto_now+1000000ull+jitter(n,LTV_V4_AUTO_JITTER_US);
    }
}
void ltv_v4_node_abort(ltv_v4_node_t *n){end_encounter(n,false);}
static bool key(ltv_v4_node_t *n,uint8_t k[32])
{
    memset(k,0,32);
    if(n->cfg.key(n->cfg.security_ctx,n->cfg.peer_id,k) && nz(k,32)) return true;
    wipe(k,32);n->security_errors++;return false;
}
static bool nonce(ltv_v4_node_t *n,uint8_t v[16])
{
    memset(v,0,16);
    if(n->cfg.entropy(n->cfg.security_ctx,v,16) && nz(v,16)) return true;
    wipe(v,16);n->security_errors++;return false;
}
static void local_neg(ltv_v4_node_t *n,ltv_handshake_frame_t *f,uint8_t type,uint16_t sid)
{
    memset(f,0,sizeof(*f));f->pkt_type=type;f->src_id=n->cfg.node_id;
    f->dst_id=n->cfg.peer_id;f->session_id=sid;f->capabilities=LTV_CAP_FRAG_SUPPORT;
    f->negotiated_sf=n->cfg.fixed_mod.sf;f->negotiated_bw_khz=n->cfg.fixed_mod.bw_khz;
    f->negotiated_cr_denom=n->cfg.fixed_mod.cr_denom;f->max_burst_packets=n->cfg.max_slots;
    ltv_store_build_inventory(n->store,&f->inventory,NULL);
}
/* Decode only a tentative routing/policy hint; no state, inventory or RF
 * parameter is adopted until the authenticated handshake accepts it. */
static bool hint(const ltv_v4_node_t *n,const uint8_t *p,size_t len,uint8_t type,
                 ltv_handshake_frame_t *f)
{
    if(!p || len<127u || len>LTV_V4_HS_NEG_MAX ||
       p[0]!=LTV_DTN_MAGIC || p[1]!=((LTV_DTN_V4_VERSION<<4)|type)) return false;
    uint8_t tmp[LTV_V4_HS_NEG_MAX-48u];size_t b=len-48u;
    memcpy(tmp,p,b);tmp[1]=(uint8_t)((LTV_DTN_VERSION<<4)|type);
    return ltv_decode_handshake(tmp,b,f) &&
        (f->src_id==n->cfg.peer_id || (n->peers && n->state==LTV_V4_NODE_IDLE &&
         type==LTV_PKT_HS_OFFER && f->src_id<n->cfg.node_id &&
         ltv_v4_peers_allowed(n->peers,f->src_id))) &&
        f->dst_id==n->cfg.node_id && f->capabilities==LTV_CAP_FRAG_SUPPORT &&
        f->data_channel_idx==0u && f->negotiated_sf==n->cfg.fixed_mod.sf &&
        f->negotiated_bw_khz==n->cfg.fixed_mod.bw_khz &&
        f->negotiated_cr_denom==n->cfg.fixed_mod.cr_denom &&
        (type!=LTV_PKT_HS_ACCEPT || f->max_burst_packets<=n->cfg.max_slots);
}
static void schedule_hs(ltv_v4_node_t *n,uint64_t now,bool new_step)
{
    if(new_step){n->attempts=0;n->hs_pending=false;}
    if(n->attempts>=MAX_ATTEMPTS || n->hs_pending) return;
    n->hs_pending=true;n->next_tx=now+GUARD_US;
    if(n->peers && !new_step)n->next_tx+=jitter(n,150000u);
}
static bool init_node(ltv_v4_node_t *n,const ltv_v4_node_cfg_t *cfg,
    ltv_radio_hal_t *radio,ltv_bundle_store_t *store,ltv_v4_peers_t *peers)
{
    if(!n || !cfg || !radio || !store || !cfg->node_id ||
       (peers ? cfg->peer_id!=0u : !cfg->peer_id) ||
       cfg->node_id==cfg->peer_id || cfg->node_id!=store->local_node_id ||
       cfg->role>LTV_ROLE_GATEWAY_FIXED || !cfg->max_slots ||
       cfg->max_slots>LTV_DTN_MAX_BURST_SLOTS || !cfg->key || !cfg->entropy ||
       !radio->init || !radio->configure || !radio->start_rx_continuous ||
       !radio->cad_check || !radio->transmit || !radio->poll_rx || !radio->standby ||
       !ltv_lora_validate_modulation(&radio->board,&cfg->fixed_mod) ||
       !cfg->fixed_mod.explicit_header || !cfg->fixed_mod.crc_enabled) return false;
    memset(n,0,sizeof(*n));n->cfg=*cfg;n->radio=radio;n->store=store;n->peers=peers;
    if(radio->init(radio)!=LTV_RADIO_OK ||
       radio->configure(radio,&cfg->fixed_mod)!=LTV_RADIO_OK || !receive(n)){
        n->state=LTV_V4_NODE_FAULT;(void)radio->standby(radio);return false;
    }
    return true;
}
bool ltv_v4_node_init(ltv_v4_node_t *n,const ltv_v4_node_cfg_t *cfg,
    ltv_radio_hal_t *radio,ltv_bundle_store_t *store)
{return init_node(n,cfg,radio,store,NULL);}
bool ltv_v4_node_init_auto(ltv_v4_node_t *n,const ltv_v4_node_cfg_t *cfg,
    ltv_radio_hal_t *radio,ltv_bundle_store_t *store,ltv_v4_peers_t *peers,
    const uint16_t *ids,size_t count,uint64_t now)
{
    if(!cfg || !peers || !cfg->entropy || now>UINT64_MAX-MAX_SESSION_US-2000000ull ||
       !ltv_v4_peers_init(peers,cfg->node_id,ids,count,now))return false;
    uint64_t max_toa=ltv_lora_time_on_air_us(&cfg->fixed_mod,255u);
    uint8_t seed[16]={0};
    if(!max_toa || max_toa>LTV_V4_AUTO_AIRTIME_CAP_US ||
       !cfg->entropy(cfg->security_ctx,seed,sizeof(seed)) || !nz(seed,sizeof(seed))){
        wipe(seed,sizeof(seed));memset(peers,0,sizeof(*peers));return false;
    }
    /* Hash entropy first, then append both ID bytes as separate steps.
     * XORing the ID into the initial state before a correlated first
     * entropy byte can cancel the distinguishing bits entirely. */
    uint32_t rng=2166136261u;
    for(size_t i=0;i<sizeof(seed);i++)rng=(rng^seed[i])*16777619u;
    rng=(rng^(uint8_t)(cfg->node_id>>8))*16777619u;
    rng=(rng^(uint8_t)cfg->node_id)*16777619u;
    wipe(seed,sizeof(seed));if(!rng)rng=1u;
    if(!init_node(n,cfg,radio,store,peers)){memset(peers,0,sizeof(*peers));return false;}
    n->timing_rng=rng;n->auto_now=now;n->auto_next=now+jitter(n,LTV_V4_AUTO_JITTER_US);
    n->airtime_credit_us=LTV_V4_AUTO_AIRTIME_CAP_US;n->airtime_refill_at=now;
    return true;
}
bool ltv_v4_node_start(ltv_v4_node_t *n,uint64_t now)
{
    if(!n || n->state!=LTV_V4_NODE_IDLE || !n->radio || !n->cfg.peer_id ||
       (n->peers && (n->peers->active_peer!=n->cfg.peer_id || now!=n->auto_now))) return false;
    uint8_t k[32],v[16],p[255];
    if(!key(n,k)) return false;
    if(!nonce(n,v)){wipe(k,32);return false;}
    uint16_t sid=(uint16_t)(((uint16_t)v[0]<<8)|v[1]);if(!sid) sid=1u;
    ltv_handshake_frame_t f;local_neg(n,&f,LTV_PKT_HS_OFFER,sid);
    size_t w=ltv_v4_hs_begin(&n->hs,k,&f,v,p,sizeof(p));wipe(k,32);
    if(!w){n->security_errors++;return false;}
    n->state=LTV_V4_NODE_HANDSHAKE;n->session_deadline=now+MAX_SESSION_US;
    schedule_hs(n,now,true);return true;
}
/* CAD before sealing any counter-bearing frame. Busy never burns a counter. */
static int cad(ltv_v4_node_t *n,uint64_t now)
{
    bool busy=false;
    if(n->radio->cad_check(n->radio,&busy)!=LTV_RADIO_OK){n->radio_errors++;return -1;}
    if(!busy) return 1;
    n->cad_busy++;n->next_tx=now+CAD_BACKOFF_US;
    if(n->peers)n->next_tx+=jitter(n,150000u);
    return receive(n)?0:-1;
}
static bool send(ltv_v4_node_t *n,const uint8_t *p,size_t w,uint64_t now)
{
    if(!w || w>255u) return false;
    uint64_t t=toa(n,w);
    if(n->peers){
        if(!t || t>n->airtime_credit_us){n->airtime_denied++;return false;}
        /* Charge BEFORE calling HAL, even if TX fails/has ambiguous outcome.
         * Budget uses modeled LoRa airtime, not measured RF occupancy. */
        n->airtime_credit_us-=t;
        n->airtime_charged_us=UINT64_MAX-n->airtime_charged_us<t?
            UINT64_MAX:n->airtime_charged_us+t;
    }
    if(n->radio->transmit(n->radio,p,(uint8_t)w,(uint32_t)(t/1000u+500u))!=LTV_RADIO_OK){
        n->radio_errors++;return false;
    }
    n->physical_tx++;n->next_tx=now+t+GUARD_US;return receive(n);
}
static bool start_tx(ltv_v4_node_t *n,uint64_t now)
{
    if(!ltv_v4_burst_tx_begin(&n->burst)) return false;
    n->state=LTV_V4_NODE_TX;n->next_tx=now+GUARD_US;
    n->deadline=now+3000000ull+(2u*n->burst.count+1u)*(toa(n,255u)+400000ull);
    return true;
}
static bool start_rx(ltv_v4_node_t *n,uint64_t now,bool first)
{
    if(!ltv_v4_burst_rx_begin(&n->burst)) return false;
    n->state=first?LTV_V4_NODE_FIRST_RX:LTV_V4_NODE_RX;
    n->deadline=now+(first?MAX_ATTEMPTS*retry(n)+gap(n):3000000ull+gap(n));
    return true;
}
static bool ready(ltv_v4_node_t *n,uint64_t now,bool initiator)
{
    if(!ltv_v4_burst_bind(&n->burst,&n->hs,n->store)) return false;
    n->sessions++;
    return initiator?start_tx(n,now):start_rx(n,now,true);
}
static void handshake_rx(ltv_v4_node_t *n,const uint8_t *p,size_t len,uint8_t t,uint64_t now)
{
    uint8_t out[255],k[32],v[16];ltv_handshake_frame_t f,local;
    size_t w=0;
    if(n->state==LTV_V4_NODE_IDLE && t==LTV_PKT_HS_OFFER){
        if(!hint(n,p,len,t,&f))return;
        if(n->peers){
            const ltv_v4_peer_t *e=ltv_v4_peers_get(n->peers,f.src_id);
            if(!e || n->peers->active_peer || now<e->next_due_us || f.src_id>=n->cfg.node_id ||
               n->airtime_credit_us<toa(n,255u))return;
            memset(k,0,sizeof(k));
            if(!n->cfg.key(n->cfg.security_ctx,f.src_id,k) || !nz(k,32) ||
               !ltv_v4_hs_verify_offer(k,p,len,&f)){
                wipe(k,32);n->security_errors++;return;
            }
        }else if(!key(n,k))return;
        if(!nonce(n,v)){wipe(k,32);return;}
        local_neg(n,&local,LTV_PKT_HS_ACCEPT,f.session_id);local.dst_id=f.src_id;
        if(local.max_burst_packets>f.max_burst_packets) local.max_burst_packets=f.max_burst_packets;
        w=ltv_v4_hs_reply(&n->hs,k,p,len,&local,v,out,sizeof(out));wipe(k,32);
        if(!w){n->security_errors++;return;}
        if(n->peers){
            if(!ltv_v4_peers_accept(n->peers,f.src_id,now)){ltv_v4_hs_reset(&n->hs);return;}
            n->cfg.peer_id=f.src_id;
        }
        n->state=LTV_V4_NODE_HANDSHAKE;n->session_deadline=now+MAX_SESSION_US;
        schedule_hs(n,now,true);return;
    }
    if(n->state==LTV_V4_NODE_FIRST_RX && t==LTV_V4_PKT_CONFIRM){
        if(ltv_v4_hs_confirm(&n->hs,p,len,out,sizeof(out))) schedule_hs(n,now,false);
        return;
    }
    if(n->state!=LTV_V4_NODE_HANDSHAKE) return;
    ltv_v4_hs_phase_t old=n->hs.phase;
    if(t==LTV_PKT_HS_OFFER && old==LTV_V4_HS_WAIT_CONFIRM)
        w=ltv_v4_hs_reply(&n->hs,NULL,p,len,NULL,NULL,out,sizeof(out));
    else if(t==LTV_PKT_HS_ACCEPT && (old==LTV_V4_HS_WAIT_ACCEPT || old==LTV_V4_HS_WAIT_ACK)){
        if(!hint(n,p,len,t,&f) || !key(n,k)) return;
        w=ltv_v4_hs_accept(&n->hs,k,p,len,out,sizeof(out));wipe(k,32);
    }else if(t==LTV_V4_PKT_CONFIRM && (old==LTV_V4_HS_WAIT_CONFIRM || old==LTV_V4_HS_READY))
        w=ltv_v4_hs_confirm(&n->hs,p,len,out,sizeof(out));
    else if(t==LTV_V4_PKT_CONFIRM_ACK && old==LTV_V4_HS_WAIT_ACK){
        if(ltv_v4_hs_finish(&n->hs,p,len)){
            n->hs_pending=false;if(!ready(n,now,true)) ltv_v4_node_abort(n);
        }else n->security_errors++;
        return;
    }else return;
    if(w) schedule_hs(n,now,old!=n->hs.phase);
    else n->security_errors++;
}
static void queue_sack(ltv_v4_node_t *n,uint64_t now,bool timeout)
{
    n->state=LTV_V4_NODE_SACK;n->sack_timeout=timeout;
    n->next_tx=now+GUARD_US;n->deadline=now+gap(n);
}
static void packet(ltv_v4_node_t *n,const uint8_t *p,size_t len,const ltv_rx_result_t *r,uint64_t now)
{
    if(len<2u || p[0]!=LTV_DTN_MAGIC || p[1]>>4!=LTV_DTN_V4_VERSION) return;
    uint8_t t=p[1]&0x0fu;
    if(t==LTV_PKT_HS_OFFER || t==LTV_PKT_HS_ACCEPT || t==LTV_V4_PKT_CONFIRM || t==LTV_V4_PKT_CONFIRM_ACK){
        handshake_rx(n,p,len,t,now);return;
    }
    if(n->state==LTV_V4_NODE_RX || n->state==LTV_V4_NODE_FIRST_RX){
        if(!ltv_v4_burst_rx_ingest(&n->burst,p,len)) return;
        n->physical_rx++;n->last_rssi=r->rssi_dbm;n->last_snr=r->snr_db;
        n->hs_pending=false;n->state=LTV_V4_NODE_RX;n->deadline=now+gap(n);
        if(ltv_v4_burst_rx_end_seen(&n->burst)) queue_sack(n,now,false);
    }else if(n->state==LTV_V4_NODE_WAIT_SACK){
        uint8_t flags;
        if(!ltv_v4_burst_tx_sack(&n->burst,p,len,&flags)) return;
        n->sacks_rx++;n->rounds++;
        if(flags&LTV_SACK_FLAG_SESSION_COMPLETE)end_encounter(n,true);
        else if(n->rounds>=MAX_ROUNDS)ltv_v4_node_abort(n);
        else if(flags&LTV_SACK_FLAG_TURN_HANDOFF){if(!start_rx(n,now,false)) ltv_v4_node_abort(n);}
        else if(!start_tx(n,now)) ltv_v4_node_abort(n);
    }
}
static void expire(ltv_v4_node_t *n)
{ n->timeouts++;ltv_v4_node_abort(n); }
void ltv_v4_node_tick(ltv_v4_node_t *n,uint64_t now)
{
    if(!n || !n->radio || n->state==LTV_V4_NODE_FAULT) return;
    if(n->peers){
        if(now<n->auto_now || now>UINT64_MAX-MAX_SESSION_US-2000000ull)return;
        n->auto_now=now;refill_airtime(n,now);
    }
    if(n->state!=LTV_V4_NODE_IDLE && now>=n->session_deadline){expire(n);return;}
    if((n->state==LTV_V4_NODE_WAIT_SACK || n->state==LTV_V4_NODE_TX ||
        n->state==LTV_V4_NODE_SACK) && now>=n->deadline){expire(n);return;}
    if((n->state==LTV_V4_NODE_RX || n->state==LTV_V4_NODE_FIRST_RX) && now>=n->deadline){
        if(n->burst.rx_seen) queue_sack(n,now,true);
        else {expire(n);return;}
    }
    for(unsigned i=0;i<36u;i++){
        uint8_t p[255];ltv_rx_result_t r={0};
        ltv_radio_status_t st=n->radio->poll_rx(n->radio,p,sizeof(p),&r);
        if(st!=LTV_RADIO_OK){
            if(st!=LTV_RADIO_ERR_CRC){n->radio_errors++;ltv_v4_node_abort(n);}
            break;
        }
        if(!r.packet_received) break;
        packet(n,p,r.length,&r,now);
        if(n->state==LTV_V4_NODE_FAULT) return;
    }
    if(n->state==LTV_V4_NODE_HANDSHAKE && !n->hs_pending && now>=n->retry_at){
        if(n->attempts>=MAX_ATTEMPTS){expire(n);return;}
        schedule_hs(n,now,false);
    }
    if((n->state==LTV_V4_NODE_HANDSHAKE || n->state==LTV_V4_NODE_FIRST_RX) && n->hs_pending){
        if(now<n->next_tx) return;
        int c=cad(n,now);if(c<0){ltv_v4_node_abort(n);return;}if(!c)return;
        uint8_t p[255];size_t w=ltv_v4_hs_repeat(&n->hs,p,sizeof(p));
        if(!send(n,p,w,now)){ltv_v4_node_abort(n);return;}
        if(n->attempts++) n->handshake_retries++;
        n->hs_pending=false;n->retry_at=n->next_tx+retry(n);
        if(n->state==LTV_V4_NODE_HANDSHAKE && n->hs.phase==LTV_V4_HS_READY &&
           !n->hs.auth.initiator && !ready(n,n->next_tx,false)) ltv_v4_node_abort(n);
        return;
    }
    if(n->state==LTV_V4_NODE_IDLE && n->peers && now>=n->auto_next){
        if(n->airtime_credit_us<toa(n,255u))return;
        uint16_t peer=ltv_v4_peers_pick(n->peers,now);
        if(peer){n->cfg.peer_id=peer;if(!ltv_v4_node_start(n,now))ltv_v4_node_abort(n);}
        return;
    }
    if(n->state!=LTV_V4_NODE_TX && n->state!=LTV_V4_NODE_SACK) return;
    if(now<n->next_tx) return;
    int c=cad(n,now);if(c<0){ltv_v4_node_abort(n);return;}if(!c)return;
    uint8_t p[255];
    if(n->state==LTV_V4_NODE_TX){
        size_t w=ltv_v4_burst_tx_next(&n->burst,p,sizeof(p));
        if(!send(n,p,w,now)){ltv_v4_node_abort(n);return;}
        if(ltv_v4_burst_tx_done(&n->burst)){
            n->state=LTV_V4_NODE_WAIT_SACK;n->deadline=n->next_tx+gap(n)+toa(n,41u)+2000000ull;
        }
    }else{
        size_t scratch[LTV_DTN_MAX_BURST_SLOTS];
        bool have=n->cfg.role!=LTV_ROLE_GATEWAY_FIXED &&
            ltv_store_plan_burst(n->store,n->burst.peer_id,&n->burst.peer_inventory,1u,scratch)>0u;
        uint8_t turn=(n->rounds+1u>=MAX_ROUNDS || (n->burst.rx_empty && !have))?
            LTV_SACK_FLAG_SESSION_COMPLETE:(have?LTV_SACK_FLAG_TURN_HANDOFF:LTV_SACK_FLAG_CONTINUE);
        size_t w=ltv_v4_burst_rx_sack(&n->burst,n->sack_timeout,turn,n->last_rssi,n->last_snr,p,sizeof(p));
        if(!send(n,p,w,now)){ltv_v4_node_abort(n);return;}
        n->sacks_tx++;n->rounds++;
        if(turn==LTV_SACK_FLAG_SESSION_COMPLETE) end_encounter(n,true);
        else if(turn==LTV_SACK_FLAG_TURN_HANDOFF){if(!start_tx(n,n->next_tx))ltv_v4_node_abort(n);}
        else if(!start_rx(n,n->next_tx,false))ltv_v4_node_abort(n);
    }
}
