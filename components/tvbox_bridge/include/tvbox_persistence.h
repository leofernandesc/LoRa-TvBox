#ifndef LTV_TVBOX_PERSISTENCE_H
#define LTV_TVBOX_PERSISTENCE_H

#include "tvbox_bridge.h"
#include "dtn_bundle_store.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LTV_TVB_PERSIST_TIMEOUT_US 1000000ull
#define LTV_TVB_PERSIST_RETRY_US 100000ull

/* Single outstanding transaction; exact record snapshot protects against
 * unrelated, stale or conflicting receipts. All calls in one task. */
typedef struct {
    bool waiting;
    uint8_t sequence;
    uint64_t deadline_us;
    uint64_t next_send_us;
    size_t cursor;
    size_t body_len;
    uint8_t body[LTV_TVB_RECORD_MAX_BYTES];
    uint32_t requests, confirmed, rejected, timeouts, ignored;
} ltv_tvb_persist_t;

void ltv_tvb_persist_init(ltv_tvb_persist_t *p);

/* Prepare at most one serial frame per call. Timeout/negative receipt leaves
 * data in RAM, and round-robin scheduling prevents a bad record from blocking
 * unrelated records. A failed write is recovered by timeout. */
size_t ltv_tvb_persist_next(ltv_tvb_persist_t *p, const ltv_bundle_store_t *store,
                            uint64_t now_us, uint8_t *wire, size_t cap);

/* True only for a matched positive or negative receipt. A positive receipt
 * marks the exact still-present record SQLite-backed, not gateway-delivered.
 * Neither a receipt nor a timeout deletes anything. */
bool ltv_tvb_persist_receipt(ltv_tvb_persist_t *p, ltv_bundle_store_t *store,
                            uint8_t seq, const uint8_t *body, size_t len,
                            uint64_t now_us);

#ifdef __cplusplus
}
#endif
#endif
