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

#ifdef __cplusplus
}
#endif
#endif
