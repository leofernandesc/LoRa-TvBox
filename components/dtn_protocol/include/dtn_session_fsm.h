#ifndef LTV_DTN_SESSION_FSM_H
#define LTV_DTN_SESSION_FSM_H

#include "dtn_bundle_store.h"
#include "lora_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LTV_FSM_DISCOVERY_LISTEN = 0,
    LTV_FSM_WAIT_HS_ACCEPT,
    LTV_FSM_BURST_TX,
    LTV_FSM_WAIT_SACK,
    LTV_FSM_BURST_RX
} ltv_fsm_state_t;

typedef struct {
    uint16_t node_id;
    ltv_node_role_t role;
    ltv_band_plan_t band_plan;
    uint8_t max_burst_packets;   /* 1..32, default 32 */
    bool adr_enabled;
    bool manual_beacons_only; /* suppress scheduled beacons, explicit API still usable */
    uint16_t expected_peer_id; /* zero permits any peer */
    uint8_t network_psk[16];     /* Group PSK for SACK / Gateway Custody authentication */
    uint32_t beacon_interval_ms; /* e.g., 5000 ms Gateway, 8000 ms Boat */
    bool tvbox_durable_ready;    /* True when local TV Box / SQLite storage commits synchronously */
} ltv_dtn_node_cfg_t;

typedef struct {
    ltv_dtn_node_cfg_t cfg;
    ltv_radio_hal_t *radio;
    ltv_bundle_store_t *store;

    ltv_fsm_state_t state;
    uint64_t next_beacon_us;
    uint64_t state_deadline_us;
    uint32_t rng_state;

    /* Active session context */
    uint16_t peer_id;
    uint8_t peer_role;
    uint16_t session_id;
    uint8_t data_channel_idx;
    ltv_lora_modulation_t session_mod;
    ltv_inventory_summary_t peer_inventory;

    uint8_t current_burst_id;
    size_t planned_indices[LTV_DTN_MAX_BURST_SLOTS];
    size_t planned_count;
    size_t tx_slot_cursor;
    uint32_t rx_burst_bitmap;
    uint8_t rx_expected_burst_id;
    int16_t last_rx_rssi_dbm;
    int8_t last_rx_snr_db;
    uint8_t burst_rounds_done;
    uint8_t session_max_burst;
    bool cad_pending;
    bool rx_burst_seen;
    uint64_t tx_not_before_us;
    uint64_t session_deadline_us;

    /* Telemetry counters */
    uint32_t beacons_tx;
    uint32_t handshakes_completed;
    uint32_t data_packets_tx;
    uint32_t data_packets_rx;
    uint32_t sacks_tx;
    uint32_t sacks_rx;
    uint32_t retransmissions_saved_by_bloom;
    uint32_t cad_deferrals;
    uint32_t adr_profile_switches;
    uint32_t empty_turns_tx;
    uint32_t session_timeouts;
    uint32_t radio_errors;
} ltv_dtn_node_t;

/* Recommend SF, BW, and TX power from measured RSSI/SNR + recent burst delivery ratio */
void ltv_adr_recommend(const ltv_band_plan_t *plan,
                       int16_t rssi_dbm,
                       int8_t snr_db,
                       uint8_t loss_pct,
                       int8_t board_max_dbm,
                       ltv_lora_modulation_t *out_mod);

bool ltv_dtn_node_init(ltv_dtn_node_t *node,
                       const ltv_dtn_node_cfg_t *cfg,
                       ltv_radio_hal_t *radio,
                       ltv_bundle_store_t *store);

/* Non-blocking step of the 5-stage LoRa/DTN protocol */
void ltv_dtn_node_tick(ltv_dtn_node_t *node, uint64_t now_us);

/* Force immediate beacon (useful in bench tests & event-driven encounters) */
bool ltv_dtn_node_send_beacon(ltv_dtn_node_t *node, uint64_t now_us);

#ifdef __cplusplus
}
#endif

#endif /* LTV_DTN_SESSION_FSM_H */
