#include "dtn_session_fsm.h"
#include <string.h>

#define SESSION_MAX_ROUNDS 6u
#define SESSION_MAX_US 60000000ull
#define TURN_GUARD_US 20000ull
#define CAD_BACKOFF_US 250000ull


static uint32_t fsm_rand(ltv_dtn_node_t *n)
{
    uint32_t x = n->rng_state ? n->rng_state : (0x9E3779B9u ^ n->cfg.node_id);
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    n->rng_state = x;
    return x;
}

void ltv_adr_recommend(const ltv_band_plan_t *plan,
                       int16_t rssi_dbm,
                       int8_t snr_db,
                       uint8_t loss_pct,
                       int8_t board_max_dbm,
                       ltv_lora_modulation_t *out_mod)
{
    if (!plan || !out_mod) {
        return;
    }
    if (snr_db >= -4 && rssi_dbm >= -106 && loss_pct <= 15u) {
        /* Strong contact core -> maximum burst throughput (BW500 / SF7 / CR4/5) */
        *out_mod = plan->burst_fast_mod;
        /* Trim power if peer is very close (>-72 dBm) to reduce interference */
        if (rssi_dbm > -72) {
            out_mod->tx_power_dbm = 10;
        } else if (rssi_dbm < -96) {
            out_mod->tx_power_dbm = (board_max_dbm < 17) ? board_max_dbm : 17;
        }
    } else if (snr_db >= -10 && rssi_dbm >= -114 && loss_pct <= 35u) {
        /* Approaching or departing edge -> medium profile (SF8) */
        *out_mod = plan->burst_medium_mod;
        if (out_mod->tx_power_dbm > board_max_dbm) {
            out_mod->tx_power_dbm = board_max_dbm;
        }
    } else {
        /* Weak / far edge -> robust profile (SF9 / CR4/6, max allowed power) */
        *out_mod = plan->burst_robust_mod;
        out_mod->tx_power_dbm = board_max_dbm;
    }
}

static bool return_to_discovery(ltv_dtn_node_t *node, uint64_t now_us)
{
    node->state = LTV_FSM_DISCOVERY_LISTEN;
    node->peer_id = 0u;
    node->session_id = 0u;
    node->burst_rounds_done = 0u;
    node->current_burst_id = 0u;
    node->rx_expected_burst_id = 0u;
    node->rx_burst_bitmap = 0u;
    node->rx_burst_seen = false;
    node->cad_pending = false;
    node->session_deadline_us = 0u;
    /* Volatile ACK is a session-local hint, not a permanent replica receipt. */
    for (size_t k = 0; k < LTV_STORE_MAX_ITEMS; ++k)
        node->store->items[k].last_acked_peer = 0u;
    bool ok = node->radio->configure(node->radio, &node->cfg.band_plan.discovery_mod) == LTV_RADIO_OK;
    if (ok) ok = node->radio->start_rx_continuous(node->radio) == LTV_RADIO_OK;
    if (!ok) {
        node->radio_errors++;
        (void)node->radio->standby(node->radio);
    }

    uint32_t base_ms = node->cfg.beacon_interval_ms ? node->cfg.beacon_interval_ms : 6000u;
    uint32_t jitter_ms = fsm_rand(node) % 1000u;
    node->next_beacon_us = now_us + (uint64_t)(base_ms + jitter_ms) * 1000ull;
    return ok;
}

static bool transmit_with_cad(ltv_dtn_node_t *node, const uint8_t *buf, uint8_t len)
{
    bool busy = false;
    ltv_radio_status_t st = node->radio->cad_check(node->radio, &busy);
    if (st != LTV_RADIO_OK || busy) {
        if (busy) node->cad_deferrals++;
        if (st != LTV_RADIO_OK) node->radio_errors++;
        return false;
    }
    st = node->radio->transmit(node->radio, buf, len, 1500u);
    if (st != LTV_RADIO_OK) node->radio_errors++;
    return st == LTV_RADIO_OK;
}

bool ltv_dtn_node_init(ltv_dtn_node_t *node,
                       const ltv_dtn_node_cfg_t *cfg,
                       ltv_radio_hal_t *radio,
                       ltv_bundle_store_t *store)
{
    if (!node || !cfg || !radio || !store || !cfg->node_id ||
        !cfg->band_plan.data_channel_count || !radio->init || !radio->configure ||
        !radio->start_rx_continuous || !radio->cad_check || !radio->transmit ||
        !radio->poll_rx || !radio->standby) {
        return false;
    }
    memset(node, 0, sizeof(*node));
    node->cfg = *cfg;
    if (node->cfg.max_burst_packets == 0u || node->cfg.max_burst_packets > LTV_DTN_MAX_BURST_SLOTS) {
        node->cfg.max_burst_packets = LTV_DTN_MAX_BURST_SLOTS;
    }
    node->radio = radio;
    node->store = store;
    node->rng_state = 0x13579BDFu ^ ((uint32_t)cfg->node_id * 2654435761u);

    if (radio->init(radio) != LTV_RADIO_OK) {
        return false;
    }
    return return_to_discovery(node, 0u);
}

bool ltv_dtn_node_send_beacon(ltv_dtn_node_t *node, uint64_t now_us)
{
    if (!node || node->state != LTV_FSM_DISCOVERY_LISTEN) {
        return false;
    }
    if (node->radio->configure(node->radio, &node->cfg.band_plan.discovery_mod) != LTV_RADIO_OK) {
        node->radio_errors++;
        (void)return_to_discovery(node, now_us);
        return false;
    }
    ltv_inventory_summary_t inv;
    uint32_t digest = 0u;
    size_t urgent_cnt = 0u;
    size_t total_cnt = ltv_store_count_active(node->store, &urgent_cnt);
    ltv_store_build_inventory(node->store, &inv, &digest);

    ltv_beacon_frame_t bcn = {
        .src_id = node->cfg.node_id,
        .role = (uint8_t)node->cfg.role,
        .capabilities = (uint8_t)(LTV_CAP_BW500_FAST | LTV_CAP_FRAG_SUPPORT |
                                  (node->cfg.adr_enabled ? LTV_CAP_ADR_DYNAMIC : 0u) |
                                  0u /* Durable storage capability disabled until per-record commit proof exists. */),
        .tx_power_dbm = node->radio->active_mod.tx_power_dbm,
        .urgent_bundles = (uint16_t)urgent_cnt,
        .total_bundles = (uint16_t)total_cnt,
        .inventory_digest = digest,
        .scheduled_peer_id = 0u
    };

    uint8_t wire[32];
    size_t wlen = ltv_encode_beacon(&bcn, wire, sizeof(wire));
    bool ok = (wlen > 0u) && transmit_with_cad(node, wire, (uint8_t)wlen);
    (void)node->radio->start_rx_continuous(node->radio);

    uint32_t base_ms = node->cfg.beacon_interval_ms ? node->cfg.beacon_interval_ms : 6000u;
    node->next_beacon_us = now_us + (uint64_t)(base_ms + (fsm_rand(node) % 800u)) * 1000ull;
    if (ok) {
        node->beacons_tx++;
    }
    return ok;
}

static bool switch_to_session_channel(ltv_dtn_node_t *node)
{
    node->session_mod.freq_hz = ltv_lora_select_data_freq(&node->cfg.band_plan, node->data_channel_idx);
    if (!ltv_lora_validate_modulation(&node->radio->board, &node->session_mod) ||
        node->radio->configure(node->radio, &node->session_mod) != LTV_RADIO_OK) {
        node->radio_errors++;
        return false;
    }
    return true;
}

static uint64_t rx_guard_us(const ltv_dtn_node_t *node)
{
    /* Include maximum packet airtime and polling/turnaround margin. */
    return 800000ull + ltv_lora_time_on_air_us(&node->session_mod, 255u);
}

static uint64_t sack_guard_us(const ltv_dtn_node_t *node)
{
    return rx_guard_us(node) + 1200000ull +
        ltv_lora_time_on_air_us(&node->session_mod, 21u);
}

static void listen_for_burst(ltv_dtn_node_t *node, uint64_t now_us)
{
    if (node->radio->start_rx_continuous(node->radio) != LTV_RADIO_OK) {
        node->radio_errors++;
        (void)return_to_discovery(node, now_us);
        return;
    }
    node->rx_burst_bitmap = 0u;
    node->rx_burst_seen = false;
    node->state = LTV_FSM_BURST_RX;
    node->state_deadline_us = now_us + rx_guard_us(node) + 3000000ull;
}

static void start_data_burst_tx(ltv_dtn_node_t *node, uint64_t now_us)
{
    if (node->burst_rounds_done >= SESSION_MAX_ROUNDS) {
        (void)return_to_discovery(node, now_us);
        return;
    }
    /* Count actual inventory hits, not items excluded by the burst limit. */
    for (size_t k = 0; k < LTV_STORE_MAX_ITEMS; ++k) {
        const ltv_store_item_t *it = &node->store->items[k];
        if (it->valid && !it->delivered_to_gateway && it->origin_id != node->peer_id &&
            it->last_acked_peer != node->peer_id &&
            ltv_inventory_probably_has(&node->peer_inventory, it->origin_id,
                it->bundle_seq, it->frag_idx, it->frag_total))
            node->retransmissions_saved_by_bloom++;
    }
    node->planned_count = ltv_store_plan_burst(
        node->store, node->peer_id, &node->peer_inventory,
        node->session_max_burst, node->planned_indices);
    /* An empty sender still owns the turn and must explicitly pass it. */
    node->current_burst_id++;
    node->tx_slot_cursor = 0u;
    node->cad_pending = true;
    node->tx_not_before_us = now_us + TURN_GUARD_US;
    node->state = LTV_FSM_BURST_TX;
    node->state_deadline_us = now_us + 3000000ull +
        (uint64_t)(node->planned_count + 1u) *
        (ltv_lora_time_on_air_us(&node->session_mod, 255u) + 100000ull);
}

static void wait_for_sack(ltv_dtn_node_t *node, uint64_t now_us, uint32_t last_toa)
{
    if (node->radio->start_rx_continuous(node->radio) != LTV_RADIO_OK) {
        node->radio_errors++;
        (void)return_to_discovery(node, now_us);
        return;
    }
    node->state = LTV_FSM_WAIT_SACK;
    node->state_deadline_us = now_us + last_toa + sack_guard_us(node);
}

static void step_data_burst_tx_one_slot(ltv_dtn_node_t *node, uint64_t now_us)
{
    if (now_us >= node->state_deadline_us) {
        node->session_timeouts++;
        (void)return_to_discovery(node, now_us);
        return;
    }
    if (now_us < node->tx_not_before_us) return;
    if (node->cad_pending) {
        bool busy = false;
        ltv_radio_status_t st = node->radio->cad_check(node->radio, &busy);
        if (st != LTV_RADIO_OK || busy) {
            if (busy) node->cad_deferrals++;
            if (st != LTV_RADIO_OK) node->radio_errors++;
            (void)node->radio->start_rx_continuous(node->radio);
            node->tx_not_before_us = now_us + CAD_BACKOFF_US;
            return;
        }
        node->cad_pending = false;
    }
    if (node->planned_count == 0u) {
        uint8_t wire[5];
        size_t n = ltv_encode_empty_turn(node->session_id, node->current_burst_id, wire, sizeof(wire));
        if (!n || node->radio->transmit(node->radio, wire, (uint8_t)n, 1500u) != LTV_RADIO_OK) {
            node->radio_errors++;
            (void)return_to_discovery(node, now_us);
            return;
        }
        node->empty_turns_tx++;
        wait_for_sack(node, now_us, ltv_lora_time_on_air_us(&node->session_mod, (uint8_t)n));
        return;
    }

    size_t k = node->tx_slot_cursor;
    const ltv_store_item_t *it = &node->store->items[node->planned_indices[k]];
    ltv_data_burst_frame_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.session_id = node->session_id;
    pkt.burst_id = node->current_burst_id;
    pkt.slot_idx = (uint8_t)k;
    pkt.end_of_burst = (k + 1u == node->planned_count);
    pkt.priority = it->priority;
    pkt.origin_id = it->origin_id;
    pkt.bundle_seq = it->bundle_seq;
    pkt.frag_idx = it->frag_idx;
    pkt.frag_total = it->frag_total;
    pkt.payload_len = it->payload_len;
    if (it->payload_len > 0u) {
        memcpy(pkt.payload, it->payload, it->payload_len);
    }

    uint8_t wire[LTV_LORA_MAX_PAYLOAD_BYTES];
    size_t wlen = ltv_encode_data_burst(&pkt, wire, sizeof(wire));
    uint32_t toa = ltv_lora_time_on_air_us(&node->session_mod, (uint8_t)wlen);
    uint32_t timeout_ms = toa / 1000u + 300u;
    if (wlen > 0u && node->radio->transmit(node->radio, wire, (uint8_t)wlen, timeout_ms) == LTV_RADIO_OK) {
        node->data_packets_tx++;
    } else {
        node->radio_errors++;
        /* Keep records; recovery is a new encounter after the peer times out. */
        (void)return_to_discovery(node, now_us);
        return;
    }
    node->tx_slot_cursor++;

    if (node->tx_slot_cursor >= node->planned_count)
        wait_for_sack(node, now_us, toa);
}

static void send_sack_for_rx_burst(ltv_dtn_node_t *node, bool empty_turn, uint64_t now_us)
{
    uint8_t flags = LTV_SACK_FLAG_VOLATILE_OK;
    node->burst_rounds_done++;
    size_t scratch[LTV_DTN_MAX_BURST_SLOTS];
    bool have_reply = node->cfg.role != LTV_ROLE_GATEWAY_FIXED &&
        ltv_store_plan_burst(node->store, node->peer_id, &node->peer_inventory, 1u, scratch) > 0u;
    if (node->burst_rounds_done >= SESSION_MAX_ROUNDS || (empty_turn && !have_reply))
        flags |= LTV_SACK_FLAG_SESSION_COMPLETE;
    else if (have_reply)
        flags |= LTV_SACK_FLAG_TURN_HANDOFF;
    else
        flags |= LTV_SACK_FLAG_CONTINUE;

    /* Recommendations are informational; modulation is immutable in-session. */
    ltv_lora_modulation_t rec_mod = node->session_mod;
    ltv_sack_frame_t sack = {
        .session_id = node->session_id,
        .responder_id = node->cfg.node_id,
        .burst_id = node->rx_expected_burst_id,
        .sack_flags = flags,
        .rx_bitmap = node->rx_burst_bitmap,
        .last_rssi_dbm = node->last_rx_rssi_dbm,
        .last_snr_db = node->last_rx_snr_db,
        .recommended_sf = rec_mod.sf,
        .recommended_bw_khz = rec_mod.bw_khz,
        .recommended_tx_dbm = rec_mod.tx_power_dbm,
        .auth_mac_tag = ltv_compute_sack_mac(node->cfg.network_psk, node->session_id,
                                             node->cfg.node_id, node->rx_expected_burst_id,
                                             flags, node->rx_burst_bitmap)
    };

    uint8_t wire[32];
    size_t wlen = ltv_encode_sack(&sack, wire, sizeof(wire));
    if (!wlen || node->radio->transmit(node->radio, wire, (uint8_t)wlen, 1000u) != LTV_RADIO_OK) {
        node->radio_errors++;
        (void)return_to_discovery(node, now_us);
        return;
    }
    node->sacks_tx++;
    uint64_t after_tx = now_us + ltv_lora_time_on_air_us(&node->session_mod, (uint8_t)wlen);
    if (flags & LTV_SACK_FLAG_TURN_HANDOFF)
        start_data_burst_tx(node, after_tx);
    else if (flags & LTV_SACK_FLAG_CONTINUE)
        listen_for_burst(node, after_tx);
    else
        (void)return_to_discovery(node, after_tx);
}

static void handle_rx_packet(ltv_dtn_node_t *node, const uint8_t *buf, uint8_t len,
                             int16_t rssi_dbm, int8_t snr_db, uint64_t now_us)
{
    node->last_rx_rssi_dbm = rssi_dbm;
    node->last_rx_snr_db = snr_db;
    uint8_t ptype = ltv_wire_peek_type(buf, len);

    if (ptype == LTV_PKT_BEACON && node->state == LTV_FSM_DISCOVERY_LISTEN) {
        ltv_beacon_frame_t bcn;
        if (!ltv_decode_beacon(buf, len, &bcn) || !bcn.src_id ||
            bcn.src_id == node->cfg.node_id || bcn.role > LTV_ROLE_GATEWAY_FIXED ||
            (node->cfg.expected_peer_id && bcn.src_id != node->cfg.expected_peer_id)) {
            return;
        }
        /* Respect Gateway TDMA scheduling if Gateway designated another boat */
        if (bcn.scheduled_peer_id != 0u && bcn.scheduled_peer_id != node->cfg.node_id) {
            node->next_beacon_us = now_us + 800000ull;
            return;
        }
        /* Gateways wait for boats to initiate HS_OFFER; between two boats, skip only if both stores are empty/identical */
        if (node->cfg.role == LTV_ROLE_GATEWAY_FIXED && bcn.role == LTV_ROLE_BOAT_MOBILE &&
            bcn.total_bundles == 0u) {
            return;
        }
        ltv_inventory_summary_t my_inv;
        uint32_t my_digest = 0u;
        size_t my_total = ltv_store_count_active(node->store, NULL);
        ltv_store_build_inventory(node->store, &my_inv, &my_digest);

        if (my_total == 0u && bcn.total_bundles == 0u) {
            return;
        }
        if (my_digest == bcn.inventory_digest && my_total == bcn.total_bundles &&
            bcn.role != LTV_ROLE_GATEWAY_FIXED && node->cfg.role != LTV_ROLE_GATEWAY_FIXED) {
            return; /* Identical inventories -> zero wasted airtime! */
        }

        /* Choose optimal modulation from beacon RSSI/SNR */
        ltv_lora_modulation_t target_mod = node->cfg.band_plan.burst_fast_mod;
        if (node->cfg.adr_enabled) {
            ltv_adr_recommend(&node->cfg.band_plan, rssi_dbm, snr_db, 0u,
                              node->radio->board.max_tx_power_dbm, &target_mod);
        }

        node->peer_id = bcn.src_id;
        node->peer_role = bcn.role;
        node->session_id = (uint16_t)((fsm_rand(node) & 0xFFFEu) | 1u);
        node->data_channel_idx = (uint8_t)((node->session_id ^ node->cfg.node_id ^ bcn.src_id) %
                                           node->cfg.band_plan.data_channel_count);
        node->session_mod = target_mod;
        node->session_deadline_us = now_us + SESSION_MAX_US;

        ltv_handshake_frame_t hs = {
            .pkt_type = LTV_PKT_HS_OFFER,
            .src_id = node->cfg.node_id,
            .dst_id = bcn.src_id,
            .session_id = node->session_id,
            .capabilities = LTV_CAP_BW500_FAST | LTV_CAP_FRAG_SUPPORT | LTV_CAP_ADR_DYNAMIC,
            .data_channel_idx = node->data_channel_idx,
            .negotiated_sf = target_mod.sf,
            .negotiated_bw_khz = target_mod.bw_khz,
            .negotiated_cr_denom = target_mod.cr_denom,
            .max_burst_packets = node->cfg.max_burst_packets,
            .inventory = my_inv
        };
        uint8_t wire[LTV_LORA_MAX_PAYLOAD_BYTES];
        size_t wlen = ltv_encode_handshake(&hs, wire, sizeof(wire));
        if (wlen > 0u && transmit_with_cad(node, wire, (uint8_t)wlen)) {
            (void)node->radio->start_rx_continuous(node->radio);
            node->state = LTV_FSM_WAIT_HS_ACCEPT;
            node->state_deadline_us = now_us + 2000000ull +
                2ull * ltv_lora_time_on_air_us(&node->cfg.band_plan.discovery_mod, 255u);
        } else {
            (void)return_to_discovery(node, now_us);
        }
        return;
    }

    if (ptype == LTV_PKT_HS_OFFER && node->state == LTV_FSM_DISCOVERY_LISTEN) {
        ltv_handshake_frame_t offer;
        if (!ltv_decode_handshake(buf, len, &offer) || offer.dst_id != node->cfg.node_id ||
            !offer.src_id || offer.src_id == node->cfg.node_id || !offer.session_id ||
            (node->cfg.expected_peer_id && offer.src_id != node->cfg.expected_peer_id) ||
            offer.data_channel_idx >= node->cfg.band_plan.data_channel_count ||
            !offer.max_burst_packets || offer.max_burst_packets > LTV_DTN_MAX_BURST_SLOTS) {
            return;
        }

        ltv_inventory_summary_t my_inv;
        ltv_store_build_inventory(node->store, &my_inv, NULL);

        node->peer_id = offer.src_id;
        node->session_id = offer.session_id;
        node->data_channel_idx = offer.data_channel_idx;
        node->peer_inventory = offer.inventory;
        node->session_mod = node->cfg.band_plan.burst_fast_mod;
        node->session_mod.sf = offer.negotiated_sf;
        node->session_mod.bw_khz = offer.negotiated_bw_khz;
        node->session_mod.cr_denom = offer.negotiated_cr_denom;
        node->session_mod.freq_hz = ltv_lora_select_data_freq(&node->cfg.band_plan, node->data_channel_idx);
        if (!ltv_lora_validate_modulation(&node->radio->board, &node->session_mod)) {
            (void)return_to_discovery(node, now_us);
            return;
        }
        node->session_max_burst = offer.max_burst_packets < node->cfg.max_burst_packets ?
            offer.max_burst_packets : node->cfg.max_burst_packets;
        node->session_deadline_us = now_us + SESSION_MAX_US;

        ltv_handshake_frame_t accept = offer;
        accept.max_burst_packets = node->session_max_burst;
        accept.pkt_type = LTV_PKT_HS_ACCEPT;
        accept.src_id = node->cfg.node_id;
        accept.dst_id = offer.src_id;
        accept.inventory = my_inv;

        uint8_t wire[LTV_LORA_MAX_PAYLOAD_BYTES];
        size_t wlen = ltv_encode_handshake(&accept, wire, sizeof(wire));
        if (wlen > 0u && node->radio->transmit(node->radio, wire, (uint8_t)wlen, 1000u) == LTV_RADIO_OK) {
            node->handshakes_completed++;
            if (switch_to_session_channel(node))
                listen_for_burst(node, now_us + ltv_lora_time_on_air_us(&node->cfg.band_plan.discovery_mod, (uint8_t)wlen));
            else
                (void)return_to_discovery(node, now_us);
        } else {
            (void)return_to_discovery(node, now_us);
        }
        return;
    }

    if (ptype == LTV_PKT_HS_ACCEPT && node->state == LTV_FSM_WAIT_HS_ACCEPT) {
        ltv_handshake_frame_t accept;
        if (!ltv_decode_handshake(buf, len, &accept) ||
            accept.dst_id != node->cfg.node_id ||
            accept.src_id != node->peer_id ||
            accept.session_id != node->session_id ||
            accept.data_channel_idx != node->data_channel_idx ||
            accept.negotiated_sf != node->session_mod.sf ||
            accept.negotiated_bw_khz != node->session_mod.bw_khz ||
            accept.negotiated_cr_denom != node->session_mod.cr_denom ||
            !accept.max_burst_packets || accept.max_burst_packets > node->cfg.max_burst_packets) {
            return;
        }
        node->peer_inventory = accept.inventory;
        node->handshakes_completed++;

        node->session_max_burst = accept.max_burst_packets;
        if (switch_to_session_channel(node))
            start_data_burst_tx(node, now_us);
        else
            (void)return_to_discovery(node, now_us);
        return;
    }

    if (ptype == LTV_PKT_EMPTY_TURN && node->state == LTV_FSM_BURST_RX) {
        uint16_t session;
        uint8_t burst;
        if (!ltv_decode_empty_turn(buf, len, &session, &burst) ||
            session != node->session_id || node->rx_burst_seen ||
            burst != (uint8_t)(node->rx_expected_burst_id + 1u)) return;
        node->rx_expected_burst_id = burst;
        node->rx_burst_bitmap = 0u;
        send_sack_for_rx_burst(node, true, now_us);
        return;
    }

    if (ptype == LTV_PKT_DATA_BURST && node->state == LTV_FSM_BURST_RX) {
        ltv_data_burst_frame_t pkt;
        if (!ltv_decode_data_burst(buf, len, &pkt) || pkt.session_id != node->session_id ||
            pkt.slot_idx >= node->session_max_burst) return;
        if (!node->rx_burst_seen) {
            if (pkt.burst_id != (uint8_t)(node->rx_expected_burst_id + 1u)) return;
            node->rx_expected_burst_id = pkt.burst_id;
            node->rx_burst_seen = true;
        } else if (node->rx_expected_burst_id != pkt.burst_id) return;
        /* A slot is acknowledged once. Conflicting repeats cannot replace it. */
        if (node->rx_burst_bitmap & (1u << pkt.slot_idx)) return;

        bool dup = false;
        bool full_bundle = false;
        /* V2 DATA has no original UTC field. Never substitute receiver uptime. */
        if (ltv_store_ingest_burst_frame(node->store, &pkt, 0u,
                                         &dup, &full_bundle)) {
            node->rx_burst_bitmap |= (1u << pkt.slot_idx);
            node->data_packets_rx++;
            /* Peer demonstrably had this record when transmitting it. */
            ltv_inventory_add_item(&node->peer_inventory, pkt.origin_id, pkt.bundle_seq, pkt.frag_idx);
        }
        node->state_deadline_us = now_us + rx_guard_us(node);
        if (pkt.end_of_burst)
            send_sack_for_rx_burst(node, false, now_us);
        return;
    }

    if (ptype == LTV_PKT_SACK && node->state == LTV_FSM_WAIT_SACK) {
        ltv_sack_frame_t sack;
        if (!ltv_decode_sack(buf, len, &sack) ||
            sack.session_id != node->session_id ||
            sack.responder_id != node->peer_id ||
            sack.burst_id != node->current_burst_id) {
            return;
        }
        uint32_t expected_mac = ltv_compute_sack_mac(
            node->cfg.network_psk, sack.session_id, sack.responder_id,
            sack.burst_id, sack.sack_flags, sack.rx_bitmap);
        if (sack.auth_mac_tag != expected_mac) {
            return; /* Reject unauthenticated / corrupted SACK */
        }

        uint8_t turn = sack.sack_flags & (LTV_SACK_FLAG_TURN_HANDOFF |
            LTV_SACK_FLAG_SESSION_COMPLETE | LTV_SACK_FLAG_CONTINUE);
        uint32_t allowed = node->planned_count == 32u ? UINT32_MAX :
            ((1u << node->planned_count) - 1u);
        const uint8_t allowed_flags = LTV_SACK_FLAG_VOLATILE_OK |
            LTV_SACK_FLAG_TURN_HANDOFF | LTV_SACK_FLAG_SESSION_COMPLETE |
            LTV_SACK_FLAG_CONTINUE;
        if (!(sack.sack_flags & LTV_SACK_FLAG_VOLATILE_OK) ||
            (sack.sack_flags & (uint8_t)~allowed_flags) ||
            (sack.rx_bitmap & ~allowed) ||
            (turn != LTV_SACK_FLAG_TURN_HANDOFF && turn != LTV_SACK_FLAG_SESSION_COMPLETE &&
             turn != LTV_SACK_FLAG_CONTINUE)) return;

        node->sacks_rx++;
        /* Exact current-burst ACKs are only session-local suppression hints.
         * Do not inflate durable replica counts or delete data. */
        for (size_t k = 0; k < node->planned_count; ++k) {
            if (sack.rx_bitmap & (1u << k))
                node->store->items[node->planned_indices[k]].last_acked_peer = node->peer_id;
        }
        node->burst_rounds_done++;
        if (turn == LTV_SACK_FLAG_SESSION_COMPLETE || node->burst_rounds_done >= SESSION_MAX_ROUNDS)
            (void)return_to_discovery(node, now_us);
        else if (turn == LTV_SACK_FLAG_TURN_HANDOFF)
            listen_for_burst(node, now_us);
        else
            start_data_burst_tx(node, now_us);
    }
}

void ltv_dtn_node_tick(ltv_dtn_node_t *node, uint64_t now_us)
{
    if (!node) {
        return;
    }

    if (node->state != LTV_FSM_DISCOVERY_LISTEN &&
        node->session_deadline_us && now_us >= node->session_deadline_us) {
        node->session_timeouts++;
        (void)return_to_discovery(node, now_us);
        return;
    }
    /* Once the response deadline expires, an already queued response is
     * not allowed to resurrect the previous exchange. Reopen discovery. */
    if ((node->state == LTV_FSM_WAIT_SACK || node->state == LTV_FSM_WAIT_HS_ACCEPT) &&
        now_us >= node->state_deadline_us) {
        node->session_timeouts++;
        (void)return_to_discovery(node, now_us);
        return;
    }
    /* Drain any received frames from radio FIFO */
    for (int iter = 0; iter < 36; ++iter) {
        uint8_t rx_buf[LTV_LORA_MAX_PAYLOAD_BYTES];
        ltv_rx_result_t rx_res;
        ltv_radio_status_t st = node->radio->poll_rx(node->radio, rx_buf, sizeof(rx_buf), &rx_res);
        if (st != LTV_RADIO_OK) {
            /* CRC loss is normal link behavior, but bus/driver failures
             * must not silently appear as an idle receiver. */
            if (st != LTV_RADIO_ERR_CRC) node->radio_errors++;
            break;
        }
        if (!rx_res.packet_received) break;
        handle_rx_packet(node, rx_buf, rx_res.length, rx_res.rssi_dbm, rx_res.snr_db, now_us);
    }

    /* Check active burst slot transmission, timeouts & periodic discovery beacon */
    if (node->state == LTV_FSM_BURST_TX) {
        step_data_burst_tx_one_slot(node, now_us);
    } else if (node->state == LTV_FSM_DISCOVERY_LISTEN) {
        if (!node->cfg.manual_beacons_only && now_us >= node->next_beacon_us) {
            (void)ltv_dtn_node_send_beacon(node, now_us);
        }
    } else if (node->state == LTV_FSM_BURST_RX && now_us >= node->state_deadline_us) {
        /* If last packet of burst was dropped (so end_of_burst flag missed), still SACK partial bitmap! */
        if (node->rx_burst_seen) {
            send_sack_for_rx_burst(node, false, now_us);
        } else {
            node->session_timeouts++;
            (void)return_to_discovery(node, now_us);
        }
    } else if (now_us >= node->state_deadline_us) {
        node->session_timeouts++;
        (void)return_to_discovery(node, now_us);
    }
}
