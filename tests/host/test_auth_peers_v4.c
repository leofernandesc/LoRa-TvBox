#include "dtn_peers_v4.h"
#include <assert.h>
#include <stdio.h>

void test_auth_peers_v4(void)
{
    ltv_v4_peers_t p;
    const uint16_t peers[]={1,4,5,7},dup[]={4,4},self[]={3},bad[]={65535},zero[]={0};
    assert(!ltv_v4_peers_init(&p,3,dup,2,0));
    assert(!ltv_v4_peers_allowed(&p,4));
    assert(!ltv_v4_peers_init(&p,3,self,1,0));
    assert(!ltv_v4_peers_init(&p,3,bad,1,0));
    assert(!ltv_v4_peers_init(&p,3,zero,1,0));
    assert(!ltv_v4_peers_init(&p,3,peers,17,0));
    assert(ltv_v4_peers_init(&p,3,peers,4,100));
    assert(!ltv_v4_peers_allowed(&p,99));
    assert(!ltv_v4_peers_accept(&p,99,100));
    assert(!ltv_v4_peers_accept(&p,4,100));
    assert(!ltv_v4_peers_get(&p,4)->authenticated);
    assert(ltv_v4_peers_pick(&p,100)==4);
    assert(!ltv_v4_peers_pick(&p,100));
    assert(!ltv_v4_peers_accept(&p,1,100));
    assert(!ltv_v4_peers_finish(&p,5,LTV_V4_PEER_AUTHENTICATED,100));
    assert(!ltv_v4_peers_finish(&p,4,LTV_V4_PEER_AUTHENTICATED,99));
    assert(ltv_v4_peers_finish(&p,4,LTV_V4_PEER_FAILED,100));
    assert(!ltv_v4_peers_get(&p,4)->authenticated);
    assert(ltv_v4_peers_get(&p,4)->next_due_us==60000100ull);
    assert(ltv_v4_peers_pick(&p,100)==5);
    assert(ltv_v4_peers_finish(&p,5,LTV_V4_PEER_AUTHENTICATED,100));
    assert(ltv_v4_peers_get(&p,5)->authenticated);
    assert(ltv_v4_peers_get(&p,5)->last_auth_us==100);
    assert(ltv_v4_peers_pick(&p,100)==7);
    assert(ltv_v4_peers_finish(&p,7,LTV_V4_PEER_AUTHENTICATED,100));
    assert(!ltv_v4_peers_pick(&p,100));
    assert(ltv_v4_peers_accept(&p,1,100));
    assert(!ltv_v4_peers_get(&p,1)->authenticated);
    assert(ltv_v4_peers_finish(&p,1,LTV_V4_PEER_AUTHENTICATED,100));
    assert(!ltv_v4_peers_accept(&p,1,101));
    assert(ltv_v4_peers_get(&p,1)->next_due_us==5000100ull);
    assert(ltv_v4_peers_accept(&p,1,5000100ull));
    assert(ltv_v4_peers_finish(&p,1,LTV_V4_PEER_FAILED,5000100ull));
    assert(ltv_v4_peers_get(&p,1)->next_due_us==10000100ull);
    assert(ltv_v4_peers_pick(&p,30000100ull)==5);
    assert(ltv_v4_peers_finish(&p,5,LTV_V4_PEER_FAILED,30000100ull));
    assert(ltv_v4_peers_get(&p,5)->last_auth_us==100);
    assert(ltv_v4_peers_pick(&p,30000100ull)==7);
    assert(ltv_v4_peers_finish(&p,7,LTV_V4_PEER_AUTHENTICATED,30000100ull));
    assert(ltv_v4_peers_pick(&p,60000100ull)==4);
    assert(ltv_v4_peers_finish(&p,4,LTV_V4_PEER_FAILED,60000100ull));
    assert(ltv_v4_peers_get(&p,4)->next_due_us==180000100ull);
    const uint16_t one[]={2};
    assert(ltv_v4_peers_init(&p,1,one,1,0));
    uint64_t now=0;
    for(unsigned i=0;i<6;i++){
        assert(ltv_v4_peers_pick(&p,now)==2);
        assert(ltv_v4_peers_finish(&p,2,LTV_V4_PEER_FAILED,now));
        uint64_t due=ltv_v4_peers_get(&p,2)->next_due_us;
        assert(due-now==(i==0?60000000ull:i==1?120000000ull:240000000ull));
        assert(!ltv_v4_peers_pick(&p,due-1));
        now=due;
    }
    assert(ltv_v4_peers_pick(&p,now)==2);
    assert(ltv_v4_peers_finish(&p,2,LTV_V4_PEER_AUTHENTICATED,now));
    assert(ltv_v4_peers_get(&p,2)->failures==0);
    assert(ltv_v4_peers_init(&p,1,one,1,UINT64_MAX-1));
    assert(ltv_v4_peers_pick(&p,UINT64_MAX-1)==2);
    assert(ltv_v4_peers_finish(&p,2,LTV_V4_PEER_FAILED,UINT64_MAX-1));
    assert(ltv_v4_peers_get(&p,2)->next_due_us==UINT64_MAX);
    assert(!ltv_v4_peers_pick(&p,UINT64_MAX));
    printf("[PASS] V4 peer scheduling: allowlist, deterministic direction, fairness, reservation, cooldown and recovery\n");
}
