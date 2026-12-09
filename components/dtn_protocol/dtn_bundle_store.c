#include "dtn_bundle_store.h"
#include <string.h>

void ltv_store_init(ltv_bundle_store_t *store, uint16_t local_node_id)
{
    if (!store) {
        return;
    }
    memset(store, 0, sizeof(*store));
    store->local_node_id = local_node_id;
    store->next_local_seq = 1u;
}

size_t ltv_store_count_active(const ltv_bundle_store_t *store, size_t *out_urgent)
{
    size_t total = 0u;
    size_t urgent = 0u;
    if (store) {
        for (size_t i = 0; i < LTV_STORE_MAX_ITEMS; ++i) {
            if (store->items[i].valid && !store->items[i].delivered_to_gateway) {
                total++;
                if (store->items[i].priority == LTV_PRIO_URGENT) {
                    urgent++;
                }
            }
        }
    }
    if (out_urgent) {
        *out_urgent = urgent;
    }
    return total;
}

static ltv_store_item_t *alloc_slot(ltv_bundle_store_t *store, uint8_t incoming_prio)
{
    for (size_t i = 0; i < LTV_STORE_MAX_ITEMS; ++i) {
        if (!store->items[i].valid || store->items[i].delivered_to_gateway) {
            memset(&store->items[i], 0, sizeof(store->items[i]));
            return &store->items[i];
        }
    }
    /* Never evict a record without confirmed durable custody. Apply
     * backpressure instead. A later SQLite-backed cache may evict only
     * after proving the durable copy exists. */
    (void)incoming_prio;
    return NULL;
}

bool ltv_store_enqueue_bundle(ltv_bundle_store_t *store, uint8_t priority,
                              uint32_t created_at_s, const uint8_t *data,
                              size_t len, uint32_t *out_bundle_seq)
{
    if (!store || (!data && len > 0u)) {
        return false;
    }
    size_t frag_total = (len == 0u) ? 1u : ((len + LTV_DTN_MAX_DATA_PAYLOAD - 1u) / LTV_DTN_MAX_DATA_PAYLOAD);
    if (frag_total > 255u) {
        return false;
    }
    /* Check free slots before committing multi-fragment bundle */
    size_t free_slots = 0u;
    for (size_t i = 0; i < LTV_STORE_MAX_ITEMS; ++i) {
        if (!store->items[i].valid || store->items[i].delivered_to_gateway) {
            free_slots++;
        }
    }
    if (frag_total > 1u && free_slots < frag_total) {
        return false;
    }

    if (priority > LTV_PRIO_LARGE_FRAGMENT || free_slots < frag_total ||
        store->next_local_seq == 0u || store->next_local_seq == UINT32_MAX) {
        return false;
    }
    uint32_t seq = store->next_local_seq++;
    uint8_t effective_prio = (frag_total > 1u && priority > LTV_PRIO_URGENT) ? LTV_PRIO_LARGE_FRAGMENT : priority;

    for (size_t f = 0; f < frag_total; ++f) {
        ltv_store_item_t *slot = alloc_slot(store, effective_prio);
        if (!slot) {
            return false;
        }
        size_t offset = f * LTV_DTN_MAX_DATA_PAYLOAD;
        size_t chunk = (len > offset) ? (len - offset) : 0u;
        if (chunk > LTV_DTN_MAX_DATA_PAYLOAD) {
            chunk = LTV_DTN_MAX_DATA_PAYLOAD;
        }
        slot->valid = true;
        slot->priority = effective_prio;
        slot->origin_id = store->local_node_id;
        slot->bundle_seq = seq;
        slot->frag_idx = (uint8_t)f;
        slot->frag_total = (uint8_t)frag_total;
        slot->created_at_s = created_at_s;
        slot->payload_len = (uint8_t)chunk;
        if (chunk > 0u) {
            memcpy(slot->payload, &data[offset], chunk);
        }
        store->stats_enqueued++;
    }

    if (out_bundle_seq) {
        *out_bundle_seq = seq;
    }
    return true;
}

static void update_reassembly(ltv_bundle_store_t *store,
                              const ltv_data_burst_frame_t *frame,
                              bool *completed_large_bundle)
{
    if (frame->frag_total <= 1u || frame->frag_total > LTV_REASM_MAX_FRAGS) {
        return;
    }
    ltv_reasm_entry_t *entry = NULL;
    for (size_t i = 0; i < LTV_REASM_MAX_BUNDLES; ++i) {
        if (store->reasm[i].active &&
            store->reasm[i].origin_id == frame->origin_id &&
            store->reasm[i].bundle_seq == frame->bundle_seq) {
            entry = &store->reasm[i];
            break;
        }
    }
    if (!entry) {
        for (size_t i = 0; i < LTV_REASM_MAX_BUNDLES; ++i) {
            if (!store->reasm[i].active) {
                entry = &store->reasm[i];
                memset(entry, 0, sizeof(*entry));
                entry->active = true;
                entry->priority = frame->priority;
                entry->origin_id = frame->origin_id;
                entry->bundle_seq = frame->bundle_seq;
                entry->frag_total = frame->frag_total;
                break;
            }
        }
    }
    if (!entry) {
        return;
    }

    uint32_t bit = 1u << frame->frag_idx;
    if ((entry->received_mask & bit) == 0u) {
        size_t offset = (size_t)frame->frag_idx * LTV_DTN_MAX_DATA_PAYLOAD;
        if (offset + frame->payload_len <= LTV_REASM_MAX_TOTAL_BYTES) {
            memcpy(&entry->data[offset], frame->payload, frame->payload_len);
            size_t end_pos = offset + frame->payload_len;
            if (end_pos > entry->total_len) {
                entry->total_len = end_pos;
            }
            entry->received_mask |= bit;
        }
        uint32_t full_mask = (frame->frag_total == 32u) ? 0xFFFFFFFFu : ((1u << frame->frag_total) - 1u);
        if (entry->received_mask == full_mask) {
            store->stats_reassembled_bundles++;
            if (completed_large_bundle) {
                *completed_large_bundle = true;
            }
        }
    }
}

bool ltv_store_ingest_burst_frame(ltv_bundle_store_t *store,
                                  const ltv_data_burst_frame_t *frame,
                                  uint32_t now_s,
                                  bool *was_duplicate,
                                  bool *completed_large_bundle)
{
    if (was_duplicate) *was_duplicate = false;
    if (completed_large_bundle) *completed_large_bundle = false;
    if (!store || !frame || frame->origin_id == 0u ||
        frame->bundle_seq == 0u || frame->priority > LTV_PRIO_LARGE_FRAGMENT ||
        frame->frag_total == 0u || frame->frag_idx >= frame->frag_total ||
        frame->payload_len > LTV_DTN_MAX_DATA_PAYLOAD) {
        return false;
    }

    /* Deduplicate by immutable (origin_id, bundle_seq, frag_idx) */
    for (size_t i = 0; i < LTV_STORE_MAX_ITEMS; ++i) {
        const ltv_store_item_t *it = &store->items[i];
        if (it->valid && !it->delivered_to_gateway &&
            it->origin_id == frame->origin_id &&
            it->bundle_seq == frame->bundle_seq &&
            it->frag_idx == frame->frag_idx) {
            if (it->frag_total != frame->frag_total ||
                it->priority != frame->priority ||
                it->payload_len != frame->payload_len ||
                memcmp(it->payload, frame->payload, frame->payload_len) != 0) {
                return false; /* Conflicting identity must never be ACKed. */
            }
            store->stats_rx_duplicates++;
            if (was_duplicate) *was_duplicate = true;
            return true; /* Idempotent success so SACK still sets bit=1! */
        }
    }

    ltv_store_item_t *slot = alloc_slot(store, frame->priority);
    if (!slot) {
        return false;
    }
    slot->valid = true;
    slot->priority = frame->priority;
    slot->origin_id = frame->origin_id;
    slot->bundle_seq = frame->bundle_seq;
    slot->frag_idx = frame->frag_idx;
    slot->frag_total = frame->frag_total;
    slot->created_at_s = now_s;
    slot->replica_count = 1u;
    slot->payload_len = frame->payload_len;
    if (frame->payload_len > 0u) {
        memcpy(slot->payload, frame->payload, frame->payload_len);
    }

    store->stats_rx_unique++;
    update_reassembly(store, frame, completed_large_bundle);
    return true;
}

bool ltv_store_import_cached(ltv_bundle_store_t *store,
                             const ltv_data_burst_frame_t *frame,
                             uint32_t created_at_s)
{
    if (!store || !frame) return false;
    for (size_t i = 0; i < LTV_STORE_MAX_ITEMS; ++i) {
        const ltv_store_item_t *it = &store->items[i];
        if (it->valid && it->origin_id == frame->origin_id &&
            it->bundle_seq == frame->bundle_seq && it->frag_idx == frame->frag_idx &&
            it->sqlite_backed && it->created_at_s && created_at_s &&
            it->created_at_s != created_at_s)
            return false;
    }
    if (!ltv_store_ingest_burst_frame(store, frame, created_at_s, NULL, NULL))
        return false;
    for (size_t i = 0; i < LTV_STORE_MAX_ITEMS; ++i) {
        ltv_store_item_t *it = &store->items[i];
        if (it->valid && it->origin_id == frame->origin_id &&
            it->bundle_seq == frame->bundle_seq && it->frag_idx == frame->frag_idx) {
            if (!it->sqlite_backed || created_at_s) it->created_at_s = created_at_s;
            it->sqlite_backed = true;
            return true;
        }
    }
    return false;
}

const ltv_reasm_entry_t *ltv_store_find_reassembled(const ltv_bundle_store_t *store,
                                                    uint16_t origin_id,
                                                    uint32_t bundle_seq)
{
    if (!store) {
        return NULL;
    }
    for (size_t i = 0; i < LTV_REASM_MAX_BUNDLES; ++i) {
        const ltv_reasm_entry_t *e = &store->reasm[i];
        if (e->active && e->origin_id == origin_id && e->bundle_seq == bundle_seq) {
            uint32_t full_mask = (e->frag_total == 32u) ? 0xFFFFFFFFu : ((1u << e->frag_total) - 1u);
            if (e->received_mask == full_mask) {
                return e;
            }
        }
    }
    return NULL;
}

void ltv_store_build_inventory(const ltv_bundle_store_t *store,
                               ltv_inventory_summary_t *out_inv,
                               uint32_t *out_digest)
{
    if (!store || !out_inv) {
        return;
    }
    ltv_inventory_clear(out_inv);
    uint32_t digest = 0x811C9DC5u;

    /* Collect distinct origins for watermark computation */
    uint16_t origins[LTV_DTN_MAX_WATERMARKS] = {0};
    uint8_t origin_cnt = 0u;

    for (size_t i = 0; i < LTV_STORE_MAX_ITEMS; ++i) {
        const ltv_store_item_t *it = &store->items[i];
        if (!it->valid || it->delivered_to_gateway) {
            continue;
        }
        ltv_inventory_add_item(out_inv, it->origin_id, it->bundle_seq, it->frag_idx);

        digest ^= ((uint32_t)it->origin_id << 16) ^ it->bundle_seq ^ it->frag_idx;
        digest *= 0x01000193u;

        bool known = false;
        for (uint8_t k = 0; k < origin_cnt; ++k) {
            if (origins[k] == it->origin_id) {
                known = true;
                break;
            }
        }
        if (!known && origin_cnt < LTV_DTN_MAX_WATERMARKS) {
            origins[origin_cnt++] = it->origin_id;
        }
    }

    /* Compute contiguous sequence 1..W per origin for single-fragment bundles */
    for (uint8_t k = 0; k < origin_cnt; ++k) {
        uint16_t oid = origins[k];
        uint32_t contig = 0u;
        for (;;) {
            uint32_t target = contig + 1u;
            bool found = false;
            for (size_t i = 0; i < LTV_STORE_MAX_ITEMS; ++i) {
                const ltv_store_item_t *it = &store->items[i];
                if (it->valid && !it->delivered_to_gateway &&
                    it->origin_id == oid && it->frag_total == 1u && it->bundle_seq == target) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                break;
            }
            contig = target;
        }
        if (contig > 0u && out_inv->watermark_count < LTV_DTN_MAX_WATERMARKS) {
            out_inv->watermarks[out_inv->watermark_count].origin_id = oid;
            out_inv->watermarks[out_inv->watermark_count].contig_seq = contig;
            out_inv->watermark_count++;
        }
    }

    if (out_digest) {
        *out_digest = digest;
    }
}

static bool item_is_better(const ltv_store_item_t *a, const ltv_store_item_t *b)
{
    /* 1. Lower priority enum = more urgent */
    if (a->priority != b->priority) {
        return a->priority < b->priority;
    }
    /* 2. For Urgent messages, smaller payload goes first to clear critical alerts fast */
    if (a->priority == LTV_PRIO_URGENT && a->payload_len != b->payload_len) {
        return a->payload_len < b->payload_len;
    }
    /* 3. Fewer replicas in network goes first (maximize epidemic spread of rare data) */
    if (a->replica_count != b->replica_count) {
        return a->replica_count < b->replica_count;
    }
    /* 4. More recent sample timestamp goes first */
    if (a->created_at_s != b->created_at_s) {
        return a->created_at_s > b->created_at_s;
    }
    /* 5. Deterministic tie-break: bundle_seq then frag_idx */
    if (a->bundle_seq != b->bundle_seq) {
        return a->bundle_seq < b->bundle_seq;
    }
    return a->frag_idx < b->frag_idx;
}

size_t ltv_store_plan_burst(const ltv_bundle_store_t *store,
                            uint16_t peer_id,
                            const ltv_inventory_summary_t *peer_inv,
                            size_t max_slots,
                            size_t out_store_indices[LTV_DTN_MAX_BURST_SLOTS])
{
    if (!store || !out_store_indices || max_slots == 0u) {
        return 0u;
    }
    if (max_slots > LTV_DTN_MAX_BURST_SLOTS) {
        max_slots = LTV_DTN_MAX_BURST_SLOTS;
    }

    size_t candidates[LTV_STORE_MAX_ITEMS];
    size_t cand_cnt = 0u;

    for (size_t i = 0; i < LTV_STORE_MAX_ITEMS; ++i) {
        const ltv_store_item_t *it = &store->items[i];
        if (!it->valid || it->delivered_to_gateway) {
            continue;
        }
        if (peer_id != 0u && (it->origin_id == peer_id || it->last_acked_peer == peer_id)) {
            continue;
        }
        if (peer_inv && ltv_inventory_probably_has(peer_inv, it->origin_id,
                                                   it->bundle_seq, it->frag_idx, it->frag_total)) {
            continue;
        }
        candidates[cand_cnt++] = i;
    }

    /* Selection sort top max_slots candidates */
    size_t chosen = (cand_cnt < max_slots) ? cand_cnt : max_slots;
    for (size_t s = 0; s < chosen; ++s) {
        size_t best = s;
        for (size_t j = s + 1u; j < cand_cnt; ++j) {
            if (item_is_better(&store->items[candidates[j]], &store->items[candidates[best]])) {
                best = j;
            }
        }
        size_t tmp = candidates[s];
        candidates[s] = candidates[best];
        candidates[best] = tmp;
        out_store_indices[s] = candidates[s];
    }
    return chosen;
}

size_t ltv_store_apply_sack(ltv_bundle_store_t *store,
                            uint16_t peer_id,
                            const size_t burst_indices[LTV_DTN_MAX_BURST_SLOTS],
                            size_t burst_count,
                            uint32_t rx_bitmap,
                            bool gateway_custody)
{
    if (!store || !burst_indices) {
        return 0u;
    }
    size_t acked = 0u;
    for (size_t k = 0; k < burst_count && k < LTV_DTN_MAX_BURST_SLOTS; ++k) {
        if ((rx_bitmap & (1u << k)) == 0u) {
            continue;
        }
        size_t idx = burst_indices[k];
        if (idx >= LTV_STORE_MAX_ITEMS || !store->items[idx].valid) {
            continue;
        }
        acked++;
        if (gateway_custody) {
            /* Authenticated Gateway persisted record durably -> boat may purge! */
            store->items[idx].delivered_to_gateway = true;
            store->items[idx].valid = false;
            store->stats_gateway_purged++;
        } else {
            /* Boat-to-boat Store-Carry-Forward: keep local copy, track neighbor replication */
            store->items[idx].last_acked_peer = peer_id;
            if (store->items[idx].replica_count < 255u) {
                store->items[idx].replica_count++;
            }
        }
    }
    return acked;
}
