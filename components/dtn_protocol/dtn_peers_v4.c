#include "dtn_peers_v4.h"
#include <string.h>

static bool valid_id(uint16_t id){return id!=0u && id!=UINT16_MAX;}
static size_t index_of(const ltv_v4_peers_t *p,uint16_t peer)
{
    if(!p || !p->initialized || p->count>LTV_V4_MAX_PEERS)return LTV_V4_MAX_PEERS;
    for(size_t k=0;k<p->count;k++)if(p->peers[k].id==peer)return k;
    return LTV_V4_MAX_PEERS;
}
static bool clock_ok(ltv_v4_peers_t *p,uint64_t now)
{
    if(!p || !p->initialized || now<p->last_now_us)return false;
    p->last_now_us=now;return true;
}
static uint64_t add_sat(uint64_t a,uint64_t b)
{return UINT64_MAX-a<b?UINT64_MAX:a+b;}
bool ltv_v4_peers_init(ltv_v4_peers_t *p,uint16_t local,const uint16_t *ids,
                       size_t count,uint64_t now)
{
    if(!p)return false;
    /* ids must not alias p. */
    memset(p,0,sizeof(*p));
    if(!valid_id(local) || !ids || !count || count>LTV_V4_MAX_PEERS)return false;
    for(size_t k=0;k<count;k++){
        if(!valid_id(ids[k]) || ids[k]==local)return false;
        for(size_t j=0;j<k;j++)if(ids[j]==ids[k])return false;
    }
    p->local_id=local;p->count=(uint8_t)count;p->last_now_us=now;
    for(size_t k=0;k<count;k++){p->peers[k].id=ids[k];p->peers[k].next_due_us=now;}
    p->initialized=true;return true;
}
const ltv_v4_peer_t *ltv_v4_peers_get(const ltv_v4_peers_t *p,uint16_t peer)
{
    size_t k=index_of(p,peer);return k<LTV_V4_MAX_PEERS?&p->peers[k]:NULL;
}
bool ltv_v4_peers_allowed(const ltv_v4_peers_t *p,uint16_t peer)
{return ltv_v4_peers_get(p,peer)!=NULL;}
uint16_t ltv_v4_peers_pick(ltv_v4_peers_t *p,uint64_t now)
{
    if(!clock_ok(p,now) || p->active_peer || now==UINT64_MAX)return 0;
    for(size_t j=0;j<p->count;j++){
        size_t k=(p->cursor+j)%p->count;
        ltv_v4_peer_t *e=&p->peers[k];
        if(p->local_id<e->id && now>=e->next_due_us){
            p->active_peer=e->id;p->cursor=(uint8_t)((k+1u)%p->count);
            return e->id;
        }
    }
    return 0;
}
bool ltv_v4_peers_accept(ltv_v4_peers_t *p,uint16_t peer,uint64_t now)
{
    if(!clock_ok(p,now) || p->active_peer || now==UINT64_MAX || peer>=p->local_id)return false;
    size_t k=index_of(p,peer);
    if(k>=LTV_V4_MAX_PEERS || now<p->peers[k].next_due_us)return false;
    p->active_peer=peer;return true;
}
bool ltv_v4_peers_finish(ltv_v4_peers_t *p,uint16_t peer,
                         ltv_v4_peer_result_t result,uint64_t now)
{
    if(!p || !p->initialized || !peer || p->active_peer!=peer ||
       (result!=LTV_V4_PEER_FAILED && result!=LTV_V4_PEER_AUTHENTICATED) ||
       !clock_ok(p,now))return false;
    size_t k=index_of(p,peer);if(k>=LTV_V4_MAX_PEERS)return false;
    ltv_v4_peer_t *e=&p->peers[k];uint64_t delay=LTV_V4_PEER_INTERVAL_US;
    if(result==LTV_V4_PEER_AUTHENTICATED){
        e->authenticated=true;e->last_auth_us=now;e->failures=0;
    }else{
        if(e->failures<3u)e->failures++;
        delay*=1ull<<e->failures;
        if(delay>LTV_V4_PEER_MAX_BACKOFF_US)delay=LTV_V4_PEER_MAX_BACKOFF_US;
    }
    if(peer<p->local_id)delay=LTV_V4_PEER_INBOUND_COOLDOWN_US;
    e->next_due_us=add_sat(now,delay);p->active_peer=0;return true;
}
