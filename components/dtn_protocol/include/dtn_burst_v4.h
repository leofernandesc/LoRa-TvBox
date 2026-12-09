#ifndef LTV_DTN_BURST_V4_H
#define LTV_DTN_BURST_V4_H
#include "dtn_handshake_v4.h"
#include "dtn_fragment_v4.h"
#include "dtn_bundle_store.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum { LTV_V4_BURST_IDLE=0,LTV_V4_BURST_TX,LTV_V4_BURST_RX } ltv_v4_burst_phase_t;
/* Single owner; allocate in persistent RAM, not on a small task stack.
 * Zero initialize; bind exactly once per newly authenticated handshake.
 * Reset before reusing a handshake object. No concurrent store mutation
 * during an API call. Never persist or copy a live context. */
typedef struct {
    ltv_v4_hs_t *hs;
    ltv_bundle_store_t *store;
    uint16_t peer_id,session_id;
    uint8_t nonces[32],max_slots,tx_id,rx_id;
    ltv_inventory_summary_t peer_inventory;
    ltv_v4_burst_phase_t phase;
    size_t count,cursor,part;
    bool tx_empty_sent,rx_empty,rx_end;
    uint8_t rx_end_slot;
    uint32_t rx_seen,rx_bitmap;
    union {
        struct {
            size_t indices[LTV_DTN_MAX_BURST_SLOTS];
            ltv_data_burst_frame_t records[LTV_DTN_MAX_BURST_SLOTS];
        } tx;
        ltv_v4_record_rx_t rx[LTV_DTN_MAX_BURST_SLOTS];
    } work;
} ltv_v4_burst_t;

void ltv_v4_burst_reset(ltv_v4_burst_t *b);
bool ltv_v4_burst_bind(ltv_v4_burst_t *b,ltv_v4_hs_t *hs,ltv_bundle_store_t *store);
bool ltv_v4_burst_tx_begin(ltv_v4_burst_t *b);
/* A successful seal advances physical cursor; if RF send fails abort
 * encounter, retaining store. Zero means no packet or error, consult done. */
size_t ltv_v4_burst_tx_next(ltv_v4_burst_t *b,uint8_t *out,size_t cap);
bool ltv_v4_burst_tx_done(const ltv_v4_burst_t *b);
/* Only exact authenticated current-burst SACK can mark volatile hints.
 * Return turn flags to caller; never grant custody or delete records. */
bool ltv_v4_burst_tx_sack(ltv_v4_burst_t *b,const uint8_t *wire,size_t len,uint8_t *flags);
bool ltv_v4_burst_rx_begin(ltv_v4_burst_t *b);
/* True means accepted physical message, NOT necessarily store admission.
 * rx_bitmap is set only after complete record successfully enters store. */
bool ltv_v4_burst_rx_ingest(ltv_v4_burst_t *b,const uint8_t *wire,size_t len);
bool ltv_v4_burst_rx_end_seen(const ltv_v4_burst_t *b);
/* Caller chooses a single turn flag and supplies deadline status. A partial
 * bitmap is allowed after end or RX timeout with at least one valid packet.
 * Successful seal closes burst; failed RF send aborts encounter. */
size_t ltv_v4_burst_rx_sack(ltv_v4_burst_t *b,bool timeout,uint8_t turn,
    int16_t rssi,int8_t snr,uint8_t *out,size_t cap);
#ifdef __cplusplus
}
#endif
#endif
