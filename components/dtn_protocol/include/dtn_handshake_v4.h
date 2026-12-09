#ifndef LTV_DTN_HANDSHAKE_V4_H
#define LTV_DTN_HANDSHAKE_V4_H
#include "dtn_wire_v4.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LTV_V4_HS_NEG_MAX (15u + 6u*LTV_DTN_MAX_WATERMARKS + LTV_DTN_BLOOM_BYTES + 48u)
#define LTV_V4_HS_CONFIRM_BYTES 40u
#define LTV_V4_HS_ACK_BYTES 24u
#define LTV_V4_PKT_CONFIRM 7u
#define LTV_V4_PKT_CONFIRM_ACK 8u

typedef enum { LTV_V4_HS_IDLE=0, LTV_V4_HS_WAIT_ACCEPT,
    LTV_V4_HS_WAIT_CONFIRM, LTV_V4_HS_WAIT_ACK, LTV_V4_HS_READY } ltv_v4_hs_phase_t;

/* Single owner; initialize with zero/reset. Do not copy or persist.
 * Treat members as private. Caller supplies fresh nonces, pairwise root,
 * expected peer and locally authorized negotiation parameters. No aliasing
 * of inputs/outputs with context. No RF/FSM or negotiation policy here. */
typedef struct {
    ltv_auth_session_t auth;
    ltv_v4_hs_phase_t phase;
    size_t offer_len, accept_len;
    uint8_t offer[LTV_V4_HS_NEG_MAX], accept[LTV_V4_HS_NEG_MAX];
    uint8_t confirm[LTV_V4_HS_CONFIRM_BYTES], ack[LTV_V4_HS_ACK_BYTES];
} ltv_v4_hs_t;

void ltv_v4_hs_reset(ltv_v4_hs_t *h);
size_t ltv_v4_hs_begin(ltv_v4_hs_t *h,const uint8_t key[32],
    const ltv_handshake_frame_t *offer,const uint8_t nonce[16],uint8_t *out,size_t cap);
/* Verify canonical OFFER and both root-key proofs; output unchanged on failure.
 * Replayable by design: only fresh CONFIRM establishes liveness. */
bool ltv_v4_hs_verify_offer(const uint8_t key[32],const uint8_t *in,size_t len,
                            ltv_handshake_frame_t *peer);
size_t ltv_v4_hs_reply(ltv_v4_hs_t *h,const uint8_t key[32],
    const uint8_t *in,size_t len,const ltv_handshake_frame_t *accept,
    const uint8_t nonce[16],uint8_t *out,size_t cap);
size_t ltv_v4_hs_accept(ltv_v4_hs_t *h,const uint8_t key[32],
    const uint8_t *in,size_t len,uint8_t *out,size_t cap);
size_t ltv_v4_hs_confirm(ltv_v4_hs_t *h,const uint8_t *in,size_t len,
    uint8_t *out,size_t cap);
bool ltv_v4_hs_finish(ltv_v4_hs_t *h,const uint8_t *in,size_t len);
/* Retransmit identical cached outbound handshake message without rekeying.
 * Caller controls timers, bounded retries and RF ordering. */
size_t ltv_v4_hs_repeat(const ltv_v4_hs_t *h,uint8_t *out,size_t cap);
/* Release authenticated peer negotiation and session only when READY.
 * Responder must send ACK before DATA. Integrator must keep retries on
 * discovery modulation until confirmed or timeout; never reset on bad RX. */
bool ltv_v4_hs_peer(const ltv_v4_hs_t *h,ltv_handshake_frame_t *out);
/* Exact authenticated ACCEPT parameters, identical for both peers. */
bool ltv_v4_hs_negotiated(const ltv_v4_hs_t *h,ltv_handshake_frame_t *out);
ltv_auth_session_t *ltv_v4_hs_session(ltv_v4_hs_t *h);

#ifdef __cplusplus
}
#endif
#endif
