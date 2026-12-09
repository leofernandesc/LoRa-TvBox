#ifndef LTV_DTN_WIRE_V4_H
#define LTV_DTN_WIRE_V4_H

#include "dtn_auth.h"
#include "dtn_wire.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LTV_DTN_V4_VERSION 4u
#define LTV_DTN_V4_TRAILER_BYTES (4u + LTV_AUTH_TAG_BYTES)
#define LTV_DTN_V4_MAX_BODY (LTV_LORA_MAX_PAYLOAD_BYTES - LTV_DTN_V4_TRAILER_BYTES)
#define LTV_DTN_V4_MAX_DATA_PAYLOAD (LTV_DTN_V4_MAX_BODY - LTV_DTN_DATA_HDR_BYTES)

/* Detached adapter for established sessions only. Input to seal and output
 * from open are canonical V3-layout bodies; on-air body version is V4.
 * No legacy frame fallback, beacon, handshake or custody support.
 * SACK legacy MAC field must be zero; only volatile SACK is allowed.
 * On failure return 0, leaving output and session counters unchanged.
 * Input/output may overlap, but neither may overlap the session.
 * Do not dispatch returned bodies to the existing unauthenticated FSM. */
size_t ltv_v4_session_seal(ltv_auth_session_t *s, const uint8_t *body,
                           size_t len, uint8_t *out, size_t cap);
size_t ltv_v4_session_open(ltv_auth_session_t *s, const uint8_t *in,
                           size_t len, uint8_t *body, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
