#ifndef LTV_DTN_AUTH_H
#define LTV_DTN_AUTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LTV_AUTH_SHA256_BYTES 32u
#define LTV_AUTH_KEY_BYTES 32u
#define LTV_AUTH_TAG_BYTES 16u

/* Standard HMAC primitive, also supports RFC 4231 test vectors.
 * Nonempty key required; zero-length data is supported. Output must not
 * overlap key/data. Failure clears output when provided. */
bool ltv_auth_hmac_sha256(const uint8_t *key, size_t key_len,
                         const uint8_t *data, size_t data_len,
                         uint8_t out[LTV_AUTH_SHA256_BYTES]);

/* Fixed 256-bit key and 128-bit truncated HMAC for future protocol use.
 * Caller supplies a canonical, domain-separated transcript. No framing,
 * freshness, key provisioning or peer authorization is implied by this API. */
bool ltv_auth_tag(const uint8_t key[LTV_AUTH_KEY_BYTES],
                  const uint8_t *data, size_t data_len,
                  uint8_t tag[LTV_AUTH_TAG_BYTES]);
bool ltv_auth_verify(const uint8_t key[LTV_AUTH_KEY_BYTES],
                     const uint8_t *data, size_t data_len,
                     const uint8_t tag[LTV_AUTH_TAG_BYTES]);

/* Detached session-authentication foundation. Not the V3 wire protocol.
 * Caller must provide independent CSPRNG-generated nonces and a securely
 * provisioned pairwise 32-byte root key. Do not copy or persist a live context.
 * APIs are single-owner and non-reentrant. All integers are big-endian. */
#define LTV_AUTH_NONCE_BYTES 16u
#define LTV_AUTH_BODY_MAX 255u

typedef enum {
    LTV_AUTH_IDLE = 0,
    LTV_AUTH_WAIT_ACCEPT,
    LTV_AUTH_WAIT_CONFIRM,
    LTV_AUTH_ACTIVE
} ltv_auth_phase_t;

typedef struct {
    ltv_auth_phase_t phase;
    bool initiator;
    uint16_t initiator_id, responder_id, session_id;
    uint8_t initiator_nonce[LTV_AUTH_NONCE_BYTES];
    uint8_t responder_nonce[LTV_AUTH_NONCE_BYTES];
    uint8_t tx_key[LTV_AUTH_KEY_BYTES], rx_key[LTV_AUTH_KEY_BYTES];
    uint32_t tx_counter, rx_highest;
} ltv_auth_session_t;

/* Initialize/reset before use. Begin/reply wipe any previous context, even
 * on failure. Accept/confirm reject invalid inputs without activating. */
void ltv_auth_session_reset(ltv_auth_session_t *s);
bool ltv_auth_begin(ltv_auth_session_t *s, const uint8_t key[32],
                    uint16_t initiator, uint16_t responder, uint16_t session_id,
                    const uint8_t nonce_i[16], uint8_t offer_tag[16]);
/* Stateless OFFER proof verification; no freshness or session activation. */
bool ltv_auth_verify_offer(const uint8_t key[32],uint16_t i,uint16_t r,uint16_t sid,
                           const uint8_t ni[16],const uint8_t proof[16]);
bool ltv_auth_reply(ltv_auth_session_t *s, const uint8_t key[32],
                    uint16_t initiator, uint16_t responder, uint16_t session_id,
                    const uint8_t nonce_i[16], const uint8_t offer_tag[16],
                    const uint8_t nonce_r[16], uint8_t accept_tag[16]);
/* Initiator becomes active after verifying accept, but integration must
 * send confirm before any authenticated DATA. Responder requires confirm. */
bool ltv_auth_accept(ltv_auth_session_t *s, const uint8_t key[32],
                     const uint8_t nonce_r[16], const uint8_t accept_tag[16],
                     uint8_t confirm_tag[16]);
bool ltv_auth_confirm(ltv_auth_session_t *s, const uint8_t confirm_tag[16]);

/* Detached per-frame counter/tag, covering the complete canonical body.
 * Loss/gaps allowed, duplicates/reordering rejected. Every retransmission
 * must obtain a fresh counter. Never wrap; rekey at exhaustion. No buffer
 * aliasing with context or output parameters. Failed checks do not advance. */
bool ltv_auth_seal(ltv_auth_session_t *s, const uint8_t *body, size_t len,
                   uint32_t *counter, uint8_t tag[16]);
bool ltv_auth_open(ltv_auth_session_t *s, uint32_t counter,
                   const uint8_t *body, size_t len, const uint8_t tag[16]);

#ifdef __cplusplus
}
#endif
#endif
