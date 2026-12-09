#include "dtn_auth.h"
#include <limits.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "mbedtls/md.h"
#include "mbedtls/constant_time.h"
#include "mbedtls/platform_util.h"
static void wipe(void *p, size_t n) { mbedtls_platform_zeroize(p, n); }
static bool equal(const void *a, const void *b, size_t n)
{
    return mbedtls_ct_memcmp(a, b, n) == 0;
}
#else
#include <openssl/hmac.h>
#include <openssl/crypto.h>
static void wipe(void *p, size_t n) { OPENSSL_cleanse(p, n); }
static bool equal(const void *a, const void *b, size_t n)
{
    return CRYPTO_memcmp(a, b, n) == 0;
}
#endif

bool ltv_auth_hmac_sha256(const uint8_t *key, size_t key_len,
                         const uint8_t *data, size_t data_len,
                         uint8_t out[LTV_AUTH_SHA256_BYTES])
{
    if (!out) return false;
    if (!key || !key_len || key_len > INT_MAX || (!data && data_len)) {
        wipe(out, LTV_AUTH_SHA256_BYTES);
        return false;
    }
    static const uint8_t empty = 0u;
    if (!data) data = &empty;
#ifdef ESP_PLATFORM
    const mbedtls_md_info_t *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    bool ok = md && mbedtls_md_hmac(md, key, key_len, data, data_len, out) == 0;
#else
    unsigned int len = 0u;
    bool ok = HMAC(EVP_sha256(), key, (int)key_len, data, data_len, out, &len) != NULL &&
              len == LTV_AUTH_SHA256_BYTES;
#endif
    if (!ok) wipe(out, LTV_AUTH_SHA256_BYTES);
    return ok;
}

bool ltv_auth_tag(const uint8_t key[LTV_AUTH_KEY_BYTES],
                  const uint8_t *data, size_t data_len,
                  uint8_t tag[LTV_AUTH_TAG_BYTES])
{
    if (!tag) return false;
    uint8_t full[LTV_AUTH_SHA256_BYTES];
    bool ok = ltv_auth_hmac_sha256(key, LTV_AUTH_KEY_BYTES, data, data_len, full);
    if (ok) memcpy(tag, full, LTV_AUTH_TAG_BYTES);
    else wipe(tag, LTV_AUTH_TAG_BYTES);
    wipe(full, sizeof(full));
    return ok;
}

bool ltv_auth_verify(const uint8_t key[LTV_AUTH_KEY_BYTES],
                     const uint8_t *data, size_t data_len,
                     const uint8_t tag[LTV_AUTH_TAG_BYTES])
{
    if (!tag) return false;
    uint8_t expected[LTV_AUTH_TAG_BYTES];
    bool ok = ltv_auth_tag(key, data, data_len, expected);
    if (ok) ok = equal(expected, tag, sizeof(expected));
    wipe(expected, sizeof(expected));
    return ok;
}
