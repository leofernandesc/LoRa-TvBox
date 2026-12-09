#ifndef LTV_DTN_PEERS_V4_H
#define LTV_DTN_PEERS_V4_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LTV_V4_MAX_PEERS 16u
#define LTV_V4_PEER_INTERVAL_US 30000000ull
#define LTV_V4_PEER_MAX_BACKOFF_US 240000000ull
#define LTV_V4_PEER_INBOUND_COOLDOWN_US 5000000ull

/* Scheduler only: no radio, no keys, no remote state. Single owner, monotonic
 * microseconds. Configured IDs are authorization candidates, not authenticated
 * neighbors. Only a verified completed handshake may establish last_auth_us. */
typedef struct {
    uint16_t id;
    uint8_t failures;
    bool authenticated;
    uint64_t next_due_us,last_auth_us;
} ltv_v4_peer_t;

typedef struct {
    uint16_t local_id,active_peer;
    uint8_t count,cursor;
    bool initialized;
    uint64_t last_now_us;
    ltv_v4_peer_t peers[LTV_V4_MAX_PEERS];
} ltv_v4_peers_t;

typedef enum {
    LTV_V4_PEER_FAILED=0,
    LTV_V4_PEER_AUTHENTICATED=1
} ltv_v4_peer_result_t;

/* Reject duplicates, self, reserved IDs and oversized/empty allowlists.
 * A successful init replaces state; a failed init clears state. */
bool ltv_v4_peers_init(ltv_v4_peers_t *p,uint16_t local,const uint16_t *ids,
                       size_t count,uint64_t now);
bool ltv_v4_peers_allowed(const ltv_v4_peers_t *p,uint16_t peer);
/* Lower ID initiates each pair. The higher ID can send in reverse turns.
 * Round robin among due pairs. A reservation prevents overlapping sessions.
 * No remote hint or advertised inventory may affect this policy. */
uint16_t ltv_v4_peers_pick(ltv_v4_peers_t *p,uint64_t now);
/* Call only after verifying inbound OFFER using configured pair key.
 * Higher-ID responder only; does not authenticate liveness yet.
 * Inbound attempts respect cooldown as well. */
bool ltv_v4_peers_accept(ltv_v4_peers_t *p,uint16_t peer,uint64_t now);
/* Complete reservation once. AUTHENTICATED means fresh mutual handshake
 * AND successful encounter as reported by the integrating FSM. Failure
 * uses capped exponential cooldown for outbound pairs; inbound pairs use
 * a short independent cooldown to avoid asymmetric retry starvation.
 * No permanent block or custody. */
bool ltv_v4_peers_finish(ltv_v4_peers_t *p,uint16_t peer,
                         ltv_v4_peer_result_t result,uint64_t now);
const ltv_v4_peer_t *ltv_v4_peers_get(const ltv_v4_peers_t *p,uint16_t peer);
#endif
