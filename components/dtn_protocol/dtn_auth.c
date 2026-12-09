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

/* The fixed labels have no terminating NUL in the MAC transcript.
 * IDs (2 B each), session ID (2 B), nonce_i (16 B), nonce_r (16 B).
 * OFFER covers only the first 22 bytes. All later proofs bind both nonces.
 * Directional keys use HMAC-SHA256 as a domain-separated PRF under a
 * uniformly random, pairwise root key. This is not a password KDF. */
#define AUTH_CONTEXT_BYTES 38u
#define AUTH_OFFER_BYTES 22u
#define AUTH_LABEL_MAX 16u

static void auth_u16(uint8_t *p, uint16_t n)
{
    p[0] = (uint8_t)(n >> 8); p[1] = (uint8_t)n;
}
static void auth_u32(uint8_t *p, uint32_t n)
{
    p[0]=(uint8_t)(n>>24); p[1]=(uint8_t)(n>>16);
    p[2]=(uint8_t)(n>>8); p[3]=(uint8_t)n;
}
static bool nonzero(const uint8_t *p, size_t n)
{
    if (!p) return false;
    uint8_t v = 0;
    for (size_t i=0; i<n; ++i) v |= p[i];
    return v != 0;
}
static bool valid_ids(uint16_t i, uint16_t r, uint16_t sid)
{
    return i && r && i != r && sid;
}
static void auth_context(uint8_t out[AUTH_CONTEXT_BYTES], uint16_t i,
                         uint16_t r, uint16_t sid, const uint8_t ni[16],
                         const uint8_t nr[16])
{
    auth_u16(out, i); auth_u16(out+2, r); auth_u16(out+4, sid);
    memcpy(out+6, ni, 16u);
    if (nr) memcpy(out+22, nr, 16u);
    else memset(out+22, 0, 16u);
}
static bool label_hash(const uint8_t key[32], const char *label,
                       const uint8_t *ctx, size_t n, uint8_t out[32])
{
    uint8_t bytes[AUTH_LABEL_MAX + AUTH_CONTEXT_BYTES];
    size_t l = strlen(label);
    if (l > AUTH_LABEL_MAX || n > AUTH_CONTEXT_BYTES) return false;
    memcpy(bytes, label, l); memcpy(bytes+l, ctx, n);
    bool ok = ltv_auth_hmac_sha256(key, 32u, bytes, l+n, out);
    wipe(bytes, sizeof(bytes));
    return ok;
}
static bool label_tag(const uint8_t key[32], const char *label,
                      const uint8_t *ctx, size_t n, uint8_t out[16])
{
    uint8_t full[32];
    bool ok = label_hash(key, label, ctx, n, full);
    if (ok) memcpy(out, full, 16u);
    else wipe(out, 16u);
    wipe(full, sizeof(full));
    return ok;
}
static bool label_verify(const uint8_t key[32], const char *label,
                         const uint8_t *ctx, size_t n, const uint8_t tag[16])
{
    if (!tag) return false;
    uint8_t expected[16];
    bool ok = label_tag(key, label, ctx, n, expected);
    if (ok) ok = equal(expected, tag, 16u);
    wipe(expected, sizeof(expected));
    return ok;
}

void ltv_auth_session_reset(ltv_auth_session_t *s)
{
    if (s) wipe(s, sizeof(*s));
}
static void set_session(ltv_auth_session_t *s, bool initiator,
                         uint16_t i, uint16_t r, uint16_t sid,
                         const uint8_t ni[16], const uint8_t nr[16])
{
    s->initiator = initiator;
    s->initiator_id=i; s->responder_id=r; s->session_id=sid;
    memcpy(s->initiator_nonce, ni, 16u);
    if (nr) memcpy(s->responder_nonce, nr, 16u);
}
static bool derive(const uint8_t key[32], const uint8_t ctx[AUTH_CONTEXT_BYTES],
                    uint8_t i2r[32], uint8_t r2i[32])
{
    bool ok = label_hash(key, "LTV4-I2R", ctx, AUTH_CONTEXT_BYTES, i2r) &&
              label_hash(key, "LTV4-R2I", ctx, AUTH_CONTEXT_BYTES, r2i);
    if (!ok) { wipe(i2r, 32u); wipe(r2i, 32u); }
    return ok;
}
bool ltv_auth_begin(ltv_auth_session_t *s, const uint8_t key[32],
                    uint16_t i, uint16_t r, uint16_t sid,
                    const uint8_t ni[16], uint8_t offer[16])
{
    ltv_auth_session_reset(s);
    if (!offer) return false;
    wipe(offer, 16u);
    if (!s || !nonzero(key, 32u) || !valid_ids(i,r,sid) || !nonzero(ni,16u)) return false;
    uint8_t ctx[AUTH_CONTEXT_BYTES];
    auth_context(ctx,i,r,sid,ni,NULL);
    bool ok = label_tag(key,"LTV4-OFFER",ctx,AUTH_OFFER_BYTES,offer);
    if (ok) {
        set_session(s,true,i,r,sid,ni,NULL);
        s->phase=LTV_AUTH_WAIT_ACCEPT;
    }
    wipe(ctx,sizeof(ctx));
    return ok;
}
bool ltv_auth_verify_offer(const uint8_t key[32],uint16_t i,uint16_t r,uint16_t sid,
                           const uint8_t ni[16],const uint8_t proof[16])
{
    if(!nonzero(key,32u) || !valid_ids(i,r,sid) || !nonzero(ni,16u))return false;
    uint8_t ctx[AUTH_CONTEXT_BYTES];
    auth_context(ctx,i,r,sid,ni,NULL);
    bool ok=label_verify(key,"LTV4-OFFER",ctx,AUTH_OFFER_BYTES,proof);
    wipe(ctx,sizeof(ctx));return ok;
}
bool ltv_auth_reply(ltv_auth_session_t *s, const uint8_t key[32],
                    uint16_t i, uint16_t r, uint16_t sid,
                    const uint8_t ni[16], const uint8_t offer[16],
                    const uint8_t nr[16], uint8_t accept[16])
{
    ltv_auth_session_reset(s);
    if (!accept) return false;
    wipe(accept,16u);
    if (!s || !nonzero(key,32u) || !valid_ids(i,r,sid) ||
        !nonzero(ni,16u) || !nonzero(nr,16u) || equal(ni,nr,16u)) return false;
    uint8_t ctx[AUTH_CONTEXT_BYTES];
    auth_context(ctx,i,r,sid,ni,nr);
    bool ok = label_verify(key,"LTV4-OFFER",ctx,AUTH_OFFER_BYTES,offer) &&
        label_tag(key,"LTV4-ACCEPT",ctx,AUTH_CONTEXT_BYTES,accept) &&
        derive(key,ctx,s->rx_key,s->tx_key);
    if (ok) {
        set_session(s,false,i,r,sid,ni,nr);
        s->phase=LTV_AUTH_WAIT_CONFIRM;
    } else {
        ltv_auth_session_reset(s); wipe(accept,16u);
    }
    wipe(ctx,sizeof(ctx));
    return ok;
}
bool ltv_auth_accept(ltv_auth_session_t *s, const uint8_t key[32],
                     const uint8_t nr[16], const uint8_t accept[16],
                     uint8_t confirm[16])
{
    if (!confirm) return false;
    wipe(confirm,16u);
    if (!s || s->phase!=LTV_AUTH_WAIT_ACCEPT || !s->initiator ||
        !nonzero(key,32u) || !nonzero(nr,16u) || equal(s->initiator_nonce,nr,16u)) return false;
    uint8_t ctx[AUTH_CONTEXT_BYTES], i2r[32], r2i[32];
    auth_context(ctx,s->initiator_id,s->responder_id,s->session_id,s->initiator_nonce,nr);
    bool ok = label_verify(key,"LTV4-ACCEPT",ctx,AUTH_CONTEXT_BYTES,accept) &&
        derive(key,ctx,i2r,r2i) &&
        label_tag(i2r,"LTV4-CONFIRM",ctx,AUTH_CONTEXT_BYTES,confirm);
    if (ok) {
        memcpy(s->responder_nonce,nr,16u);
        memcpy(s->tx_key,i2r,32u); memcpy(s->rx_key,r2i,32u);
        s->phase=LTV_AUTH_ACTIVE;
    }
    wipe(ctx,sizeof(ctx)); wipe(i2r,sizeof(i2r)); wipe(r2i,sizeof(r2i));
    return ok;
}
bool ltv_auth_confirm(ltv_auth_session_t *s, const uint8_t confirm[16])
{
    if (!s || s->phase!=LTV_AUTH_WAIT_CONFIRM || s->initiator) return false;
    uint8_t ctx[AUTH_CONTEXT_BYTES];
    auth_context(ctx,s->initiator_id,s->responder_id,s->session_id,
                 s->initiator_nonce,s->responder_nonce);
    bool ok = label_verify(s->rx_key,"LTV4-CONFIRM",ctx,AUTH_CONTEXT_BYTES,confirm);
    if (ok) s->phase=LTV_AUTH_ACTIVE;
    wipe(ctx,sizeof(ctx));
    return ok;
}
static bool frame_tag(const uint8_t key[32], uint32_t ctr,
                      const uint8_t *body, size_t len, uint8_t tag[16])
{
    static const char label[] = "LTV4-FRAME";
    uint8_t buf[sizeof(label)-1u + 6u + LTV_AUTH_BODY_MAX];
    if (!ctr || len > LTV_AUTH_BODY_MAX || (!body && len)) return false;
    const size_t off=sizeof(label)-1u;
    memcpy(buf,label,off); auth_u32(buf+off,ctr);
    auth_u16(buf+off+4u,(uint16_t)len);
    if (len) memcpy(buf+off+6u,body,len);
    bool ok=ltv_auth_tag(key,buf,off+6u+len,tag);
    wipe(buf,sizeof(buf));
    return ok;
}
bool ltv_auth_seal(ltv_auth_session_t *s, const uint8_t *body, size_t len,
                   uint32_t *counter, uint8_t tag[16])
{
    if (counter) *counter=0u;
    if (tag) wipe(tag,16u);
    if (!s || !counter || !tag || s->phase!=LTV_AUTH_ACTIVE ||
        s->tx_counter==UINT32_MAX) return false;
    uint32_t next=s->tx_counter+1u;
    if (!frame_tag(s->tx_key,next,body,len,tag)) return false;
    s->tx_counter=next; *counter=next;
    return true;
}
bool ltv_auth_open(ltv_auth_session_t *s, uint32_t counter,
                   const uint8_t *body, size_t len, const uint8_t tag[16])
{
    if (!s || !tag || s->phase!=LTV_AUTH_ACTIVE || !counter ||
        counter<=s->rx_highest) return false;
    uint8_t expected[16];
    bool ok=frame_tag(s->rx_key,counter,body,len,expected);
    if (ok) ok=equal(expected,tag,16u);
    wipe(expected,sizeof(expected));
    if (ok) s->rx_highest=counter;
    return ok;
}
