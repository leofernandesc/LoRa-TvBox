#ifndef LTV_DTN_BUNDLE_STORE_H
#define LTV_DTN_BUNDLE_STORE_H

#include "dtn_wire.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LTV_STORE_MAX_ITEMS          256u
#define LTV_REASM_MAX_BUNDLES        8u
#define LTV_REASM_MAX_FRAGS          32u
#define LTV_REASM_MAX_TOTAL_BYTES    (LTV_REASM_MAX_FRAGS * LTV_DTN_MAX_DATA_PAYLOAD)

typedef struct {
    bool valid;
    bool sqlite_backed; /* Imported from committed SQLite */
    bool delivered_to_gateway; /* Purged once Gateway Custody SACK arrives */
    uint8_t priority;          /* ltv_bundle_prio_t */
    uint16_t origin_id;
    uint32_t bundle_seq;
    uint8_t frag_idx;
    uint8_t frag_total;
    uint32_t created_at_s;
    uint8_t replica_count;     /* Number of distinct neighbors holding this item */
    uint16_t last_acked_peer;  /* Fast check against resending to same peer */
    uint8_t payload_len;
    uint8_t payload[LTV_DTN_MAX_DATA_PAYLOAD];
} ltv_store_item_t;

typedef struct {
    bool active;
    uint8_t priority;
    uint16_t origin_id;
    uint32_t bundle_seq;
    uint8_t frag_total;
    uint32_t received_mask;
    size_t total_len;
    uint8_t data[LTV_REASM_MAX_TOTAL_BYTES];
} ltv_reasm_entry_t;

typedef struct {
    uint16_t local_node_id;
    uint32_t next_local_seq;
    ltv_store_item_t items[LTV_STORE_MAX_ITEMS];
    ltv_reasm_entry_t reasm[LTV_REASM_MAX_BUNDLES];

    /* Metrics */
    uint32_t stats_enqueued;
    uint32_t stats_rx_unique;
    uint32_t stats_rx_duplicates;
    uint32_t stats_reassembled_bundles;
    uint32_t stats_gateway_purged;
} ltv_bundle_store_t;

void ltv_store_init(ltv_bundle_store_t *store, uint16_t local_node_id);
size_t ltv_store_count_active(const ltv_bundle_store_t *store, size_t *out_urgent);

/* Enqueue arbitrary message: automatically fragments into <=240B chunks if len > 240! */
bool ltv_store_enqueue_bundle(ltv_bundle_store_t *store, uint8_t priority,
                              uint32_t created_at_s, const uint8_t *data,
                              size_t len, uint32_t *out_bundle_seq);

/* Import received burst slot (idempotent deduplication + multi-fragment reassembly) */
bool ltv_store_ingest_burst_frame(ltv_bundle_store_t *store,
                                  const ltv_data_burst_frame_t *frame,
                                  uint32_t now_s,
                                  bool *was_duplicate,
                                  bool *completed_large_bundle);

/* Import exact persisted identity without allocating a new local sequence. */
bool ltv_store_import_cached(ltv_bundle_store_t *store,
                             const ltv_data_burst_frame_t *frame,
                             uint32_t created_at_s);

/* Retrieve a completed reassembled large message */
const ltv_reasm_entry_t *ltv_store_find_reassembled(const ltv_bundle_store_t *store,
                                                    uint16_t origin_id,
                                                    uint32_t bundle_seq);

/* Build Bloom Filter + Contiguous Watermarks + 32-bit digest for Discovery/Handshake */
void ltv_store_build_inventory(const ltv_bundle_store_t *store,
                               ltv_inventory_summary_t *out_inv,
                               uint32_t *out_digest);

/* Select up to max_slots items for a Data Burst:
 * 1) Skips anything already in peer_inv or last_acked_peer == peer_id;
 * 2) Orders strictly by priority (Urgent -> Recent -> Bulk -> Frag),
 *    then smaller payload first, then newest timestamp first! */
size_t ltv_store_plan_burst(const ltv_bundle_store_t *store,
                            uint16_t peer_id,
                            const ltv_inventory_summary_t *peer_inv,
                            size_t max_slots,
                            size_t out_store_indices[LTV_DTN_MAX_BURST_SLOTS]);

/* Apply Selective ACK bitmap:
 * - If gateway_custody == true: marks confirmed items delivered & removes them!
 * - Otherwise (boat-to-boat Store-Carry-Forward): keeps items, increments replica_count,
 *   and records peer_id so they are not retransmitted to this neighbor. */
size_t ltv_store_apply_sack(ltv_bundle_store_t *store,
                            uint16_t peer_id,
                            const size_t burst_indices[LTV_DTN_MAX_BURST_SLOTS],
                            size_t burst_count,
                            uint32_t rx_bitmap,
                            bool gateway_custody);

#ifdef __cplusplus
}
#endif

#endif /* LTV_DTN_BUNDLE_STORE_H */
