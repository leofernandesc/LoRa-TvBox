#ifndef LTV_DTN_FSM_V4_H
#define LTV_DTN_FSM_V4_H
#include "dtn_burst_v4.h"
#include "dtn_peers_v4.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LTV_V4_AUTO_AIRTIME_CAP_US 10000000ull
#define LTV_V4_AUTO_AIRTIME_REFILL_DIV 100ull /* 1% modeled long-term rate */
#define LTV_V4_AUTO_JITTER_US 1000000u

typedef bool (*ltv_v4_key_fn)(void *ctx,uint16_t peer,uint8_t key[32]);
typedef bool (*ltv_v4_entropy_fn)(void *ctx,uint8_t *out,size_t len);
typedef struct {
    uint16_t node_id,peer_id; /* fixed peer for manual mode; zero for auto init */
    ltv_node_role_t role;
    uint8_t max_slots;
    ltv_lora_modulation_t fixed_mod;
    ltv_v4_key_fn key;
    ltv_v4_entropy_fn entropy;
    void *security_ctx;
} ltv_v4_node_cfg_t;

typedef enum {
    LTV_V4_NODE_IDLE=0,LTV_V4_NODE_HANDSHAKE,LTV_V4_NODE_FIRST_RX,
    LTV_V4_NODE_TX,LTV_V4_NODE_WAIT_SACK,LTV_V4_NODE_RX,
    LTV_V4_NODE_SACK,LTV_V4_NODE_FAULT
} ltv_v4_node_state_t;

/* Opt-in V4 radio FSM. Fixed common control modulation for entire encounter;
 * channel index zero is a fixed-profile marker, not a data-frequency switch.
 * Caller must supply a real pairwise key and fresh CSPRNG nonces in deployment.
 * Single owner, monotonic microseconds; radio transmit may block.
 * Allocate in persistent RAM. Manual mode unchanged; optional auto scheduler.
 * No V3 fallback or custody. */
typedef struct {
    ltv_v4_node_cfg_t cfg;
    ltv_radio_hal_t *radio;
    ltv_bundle_store_t *store;
    ltv_v4_hs_t hs;
    ltv_v4_burst_t burst;
    ltv_v4_node_state_t state;
    uint64_t deadline,session_deadline,next_tx,retry_at;
    uint8_t attempts,rounds;
    bool hs_pending,sack_timeout;
    int16_t last_rssi;
    int8_t last_snr;
    ltv_v4_peers_t *peers; /* optional caller-owned scheduler, single owner */
    uint64_t auto_now,auto_next;
    uint64_t airtime_credit_us,airtime_refill_at,airtime_charged_us;
    uint32_t timing_rng,airtime_denied; /* auto only; timing PRNG never generates nonces */
    uint32_t completed_encounters; /* local terminal authenticated SACK, not custody */
    uint32_t sessions,physical_tx,physical_rx,sacks_tx,sacks_rx,
        handshake_retries,timeouts,radio_errors,security_errors,cad_busy;
} ltv_v4_node_t;

bool ltv_v4_node_init(ltv_v4_node_t *n,const ltv_v4_node_cfg_t *cfg,
    ltv_radio_hal_t *radio,ltv_bundle_store_t *store);
/* Opt-in host-testable active polling. cfg.peer_id must be zero; peers storage
 * must outlive node, must not alias node/store/cfg or be externally mutated.
 * Init consumes one independent 16-byte entropy sample for timing only.
 * Tick uses monotonic time; abort cooldown uses last tick time. No automatic
 * firmware enablement. */
bool ltv_v4_node_init_auto(ltv_v4_node_t *n,const ltv_v4_node_cfg_t *cfg,
    ltv_radio_hal_t *radio,ltv_bundle_store_t *store,ltv_v4_peers_t *peers,
    const uint16_t *ids,size_t count,uint64_t now_us);
bool ltv_v4_node_start(ltv_v4_node_t *n,uint64_t now_us);
void ltv_v4_node_tick(ltv_v4_node_t *n,uint64_t now_us);
void ltv_v4_node_abort(ltv_v4_node_t *n);
#ifdef __cplusplus
}
#endif
#endif
