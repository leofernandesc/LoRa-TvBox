#include "tvbox_persistence.h"
#include <string.h>

_Static_assert(LTV_TVB_RECORD_PAYLOAD_MAX == LTV_DTN_MAX_DATA_PAYLOAD,
               "Serial and DTN payload sizes must agree");

static size_t encode_item(const ltv_store_item_t *it, uint8_t *out, size_t cap)
{
    if (!it->valid || it->delivered_to_gateway ||
        it->payload_len > LTV_TVB_RECORD_PAYLOAD_MAX) return 0u;
    ltv_tvb_record_t rec = {0};
    rec.origin_id = it->origin_id;
    rec.bundle_seq = it->bundle_seq;
    rec.frag_idx = it->frag_idx;
    rec.frag_total = it->frag_total;
    rec.priority = it->priority;
    rec.created_at_s = it->created_at_s;
    rec.payload_len = it->payload_len;
    memcpy(rec.payload, it->payload, rec.payload_len);
    return ltv_tvb_encode_record(&rec, out, cap);
}

void ltv_tvb_persist_init(ltv_tvb_persist_t *p)
{
    if (p) memset(p, 0, sizeof(*p));
}

static void expire_if_due(ltv_tvb_persist_t *p, uint64_t now_us)
{
    if (p->waiting && now_us >= p->deadline_us) {
        p->waiting = false;
        p->timeouts++;
        p->next_send_us = now_us + LTV_TVB_PERSIST_RETRY_US;
    }
}

size_t ltv_tvb_persist_next(ltv_tvb_persist_t *p, const ltv_bundle_store_t *store,
                            uint64_t now_us, uint8_t *wire, size_t cap)
{
    if (!p || !store || !wire) return 0u;
    expire_if_due(p, now_us);
    if (p->waiting || now_us < p->next_send_us) return 0u;

    for (size_t k = 0; k < LTV_STORE_MAX_ITEMS; ++k) {
        size_t idx = (p->cursor + k) % LTV_STORE_MAX_ITEMS;
        const ltv_store_item_t *it = &store->items[idx];
        if (it->sqlite_backed) continue;
        size_t n = encode_item(it, p->body, sizeof(p->body));
        if (!n) continue;
        uint8_t seq = (uint8_t)(p->sequence + 1u);
        size_t written = ltv_tvb_pack_frame(LTV_TVB_MSG_DURABLE_INGEST, seq,
                                            p->body, n, wire, cap);
        if (!written) return 0u;
        p->sequence = seq;
        p->body_len = n;
        p->cursor = (idx + 1u) % LTV_STORE_MAX_ITEMS;
        p->waiting = true;
        p->deadline_us = now_us + LTV_TVB_PERSIST_TIMEOUT_US;
        p->requests++;
        return written;
    }
    return 0u;
}

bool ltv_tvb_persist_receipt(ltv_tvb_persist_t *p, ltv_bundle_store_t *store,
                            uint8_t seq, const uint8_t *body, size_t len,
                            uint64_t now_us)
{
    if (!p || !store || !body) return false;
    expire_if_due(p, now_us);
    if (!p->waiting || seq != p->sequence || len != p->body_len + 1u ||
        body[0] > 1u || memcmp(body + 1u, p->body, p->body_len) != 0) {
        p->ignored++;
        return false;
    }
    p->waiting = false;
    if (!body[0]) {
        p->rejected++;
        p->next_send_us = now_us + LTV_TVB_PERSIST_RETRY_US;
        return true;
    }

    /* Revalidate live identity AND content; never mark a replacement item
     * because it happens to occupy the same cache slot. */
    uint8_t candidate[LTV_TVB_RECORD_MAX_BYTES];
    for (size_t k = 0; k < LTV_STORE_MAX_ITEMS; ++k) {
        ltv_store_item_t *it = &store->items[k];
        size_t n = encode_item(it, candidate, sizeof(candidate));
        if (n == p->body_len && memcmp(candidate, p->body, n) == 0) {
            it->sqlite_backed = true;
            p->confirmed++;
            p->next_send_us = now_us;
            return true;
        }
    }
    p->ignored++;
    p->next_send_us = now_us + LTV_TVB_PERSIST_RETRY_US;
    return false;
}
