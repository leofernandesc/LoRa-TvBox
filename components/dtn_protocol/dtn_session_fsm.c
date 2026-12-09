#include "dtn_session_fsm.h"
#include <string.h>

static uint32_t fsm_rand(ltv_dtn_node_t *n)
{
    uint32_t x = n->rng_state ? n->rng_state : (0x9E3779B9u ^ n->cfg.node_id);
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    n->rng_state = x;
    return x;
}

static uint8_t popcount32(uint32_t v)
{
    uint8_t c = 0u;
    while (v) {
        v &= (v - 1u);
        c++;
    }
    return c;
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

static void return_to_discovery(ltv_dtn_node_t *node, uint64_t now_us)
{
    node->state = LTV_FSM_DISCOVERY_LISTEN;
    node->peer_id = 0u;
    node->session_id = 0u;
    node->burst_rounds_done = 0u;
    (void)node->radio->configure(node->radio, &node->cfg.band_plan.discovery_mod);
    (void)node->radio->start_rx_continuous(node->radio);

    uint32_t base_ms = node->cfg.beacon_interval_ms ? node->cfg.beacon_interval_ms : 6000u;
    uint32_t jitter_ms = fsm_rand(node) % 1000u;
    node->next_beacon_us = now_us + (uint64_t)(base_ms + jitter_ms) * 1000ull;
}

static bool transmit_with_cad(ltv_dtn_node_t *node, const uint8_t *buf, uint8_t len)
{
    bool busy = false;
    if (node->radio->cad_check(node->radio, &busy) == LTV_RADIO_OK && busy) {
        node->cad_deferrals++;
        return false;
    }
    return (node->radio->transmit(node->radio, buf, len, 1500u) == LTV_RADIO_OK);
}

bool ltv_dtn_node_init(ltv_dtn_node_t *node,
                       const ltv_dtn_node_cfg_t *cfg,
                       ltv_radio_hal_t *radio,
                       ltv_bundle_store_t *store)
{
    if (!node || !cfg || !radio || !store) {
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
    return_to_discovery(node, 0u);
    return true;
}

bool ltv_dtn_node_send_beacon(ltv_dtn_node_t *node, uint64_t now_us)
{
    if (!node || node->state != LTV_FSM_DISCOVERY_LISTEN) {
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

static void switch_to_session_channel(ltv_dtn_node_t *node)
{
    node->session_mod.freq_hz = ltv_lora_select_data_freq(&node->cfg.band_plan, node->data_channel_idx);
    (void)node->radio->configure(node->radio, &node->session_mod);
}

static void start_data_burst_tx(ltv_dtn_node_t *node, uint64_t now_us)
{
    /* Count how many active items we skipped thanks to neighbor Bloom/watermark */
    size_t total_local = ltv_store_count_active(node->store, NULL);
    node->planned_count = ltv_store_plan_burst(
        node->store, node->peer_id, &node->peer_inventory,
        node->cfg.max_burst_packets, node->planned_indices);

    if (total_local > node->planned_count) {
        node->retransmissions_saved_by_bloom += (uint32_t)(total_local - node->planned_count);
    }

    if (node->planned_count == 0u) {
        return_to_discovery(node, now_us);
        return;
    }

    node->current_burst_id++;
    node->tx_slot_cursor = 0u;
    switch_to_session_channel(node);

    /* Respect channel access via CAD at burst start */
    bool busy = false;
    if (node->radio->cad_check(node->radio, &busy) == LTV_RADIO_OK && busy) {
        node->cad_deferrals++;
        (void)node->radio->start_rx_continuous(node->radio);
        node->state = LTV_FSM_BURST_TX;
        node->state_deadline_us = now_us + 250000ull;
        return;
    }

    node->state = LTV_FSM_BURST_TX;
    node->state_deadline_us = now_us + 8000000ull;
}

static void step_data_burst_tx_one_slot(ltv_dtn_node_t *node, uint64_t now_us)
{
    if (node->tx_slot_cursor >= node->planned_count) {
        (void)node->radio->start_rx_continuous(node->radio);
        node->state = LTV_FSM_WAIT_SACK;
        node->state_deadline_us = now_us + 1500000ull;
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
    if (wlen > 0u && node->radio->transmit(node->radio, wire, (uint8_t)wlen, 1500u) == LTV_RADIO_OK) {
        node->data_packets_tx++;
    }
    node->tx_slot_cursor++;

    if (node->tx_slot_cursor >= node->planned_count) {
        (void)node->radio->start_rx_continuous(node->radio);
        node->state = LTV_FSM_WAIT_SACK;
        node->state_deadline_us = now_us + 1500000ull; /* 1.5 s SACK timeout */
    }
}

static void send_sack_for_rx_burst(ltv_dtn_node_t *node, bool handoff_turn, uint64_t now_us)
{
    uint8_t flags = LTV_SACK_FLAG_VOLATILE_OK;
    /* Fail closed: a RAM ingest or heartbeat is not a durable commit.
     * Until the serial bridge provides a matching commit receipt for every
     * acknowledged slot, advertise volatile receipt only. */
    if (handoff_turn) {
        flags |= LTV_SACK_FLAG_TURN_HANDOFF;
    } else {
        flags |= LTV_SACK_FLAG_SESSION_COMPLETE;
    }

    ltv_lora_modulation_t rec_mod = node->session_mod;
    if (node->cfg.adr_enabled) {
        ltv_adr_recommend(&node->cfg.band_plan, node->last_rx_rssi_dbm, node->last_rx_snr_db,
                          0u, node->radio->board.max_tx_power_dbm, &rec_mod);
    }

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
    if (wlen > 0u && node->radio->transmit(node->radio, wire, (uint8_t)wlen, 1000u) == LTV_RADIO_OK) {
        node->sacks_tx++;
    }

    node->rx_burst_bitmap = 0u;
    if (handoff_turn && node->cfg.role != LTV_ROLE_GATEWAY_FIXED) {
        /* Bidirectional Store-Carry-Forward: responder now bursts its own missing records! */
        start_data_burst_tx(node, now_us);
    } else {
        return_to_discovery(node, now_us);
    }
}

static void handle_rx_packet(ltv_dtn_node_t *node, const uint8_t *buf, uint8_t len,
                             int16_t rssi_dbm, int8_t snr_db, uint64_t now_us)
{
    node->last_rx_rssi_dbm = rssi_dbm;
    node->last_rx_snr_db = snr_db;
    uint8_t ptype = ltv_wire_peek_type(buf, len);

    if (ptype == LTV_PKT_BEACON && node->state == LTV_FSM_DISCOVERY_LISTEN) {
        ltv_beacon_frame_t bcn;
        if (!ltv_decode_beacon(buf, len, &bcn) || bcn.src_id == node->cfg.node_id) {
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
            node->state_deadline_us = now_us + 1200000ull;
        }
        return;
    }

    if (ptype == LTV_PKT_HS_OFFER && node->state == LTV_FSM_DISCOVERY_LISTEN) {
        ltv_handshake_frame_t offer;
        if (!ltv_decode_handshake(buf, len, &offer) || offer.dst_id != node->cfg.node_id) {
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

        ltv_handshake_frame_t accept = offer;
        accept.pkt_type = LTV_PKT_HS_ACCEPT;
        accept.src_id = node->cfg.node_id;
        accept.dst_id = offer.src_id;
        accept.inventory = my_inv;

        uint8_t wire[LTV_LORA_MAX_PAYLOAD_BYTES];
        size_t wlen = ltv_encode_handshake(&accept, wire, sizeof(wire));
        if (wlen > 0u && node->radio->transmit(node->radio, wire, (uint8_t)wlen, 1000u) == LTV_RADIO_OK) {
            node->handshakes_completed++;
            switch_to_session_channel(node);
            (void)node->radio->start_rx_continuous(node->radio);
            node->rx_burst_bitmap = 0u;
            node->rx_expected_burst_id = 0u;
            node->state = LTV_FSM_BURST_RX;
            node->state_deadline_us = now_us + 4500000ull;
        }
        return;
    }

    if (ptype == LTV_PKT_HS_ACCEPT && node->state == LTV_FSM_WAIT_HS_ACCEPT) {
        ltv_handshake_frame_t accept;
        if (!ltv_decode_handshake(buf, len, &accept) ||
            accept.dst_id != node->cfg.node_id ||
            accept.src_id != node->peer_id ||
            accept.session_id != node->session_id) {
            return;
        }
        node->peer_inventory = accept.inventory;
        node->handshakes_completed++;

        size_t my_pending = ltv_store_plan_burst(node->store, node->peer_id, &node->peer_inventory,
                                                 node->cfg.max_burst_packets, node->planned_indices);
        if (my_pending > 0u) {
            start_data_burst_tx(node, now_us);
        } else {
            /* Initiator had nothing new, listen on data channel in case peer has data */
            switch_to_session_channel(node);
            (void)node->radio->start_rx_continuous(node->radio);
            node->state = LTV_FSM_BURST_RX;
            node->state_deadline_us = now_us + 4500000ull;
        }
        return;
    }

    if (ptype == LTV_PKT_DATA_BURST &&
        (node->state == LTV_FSM_BURST_RX || node->state == LTV_FSM_WAIT_SACK)) {
        ltv_data_burst_frame_t pkt;
        if (!ltv_decode_data_burst(buf, len, &pkt) || pkt.session_id != node->session_id) {
            return;
        }
        node->state = LTV_FSM_BURST_RX;
        if (node->rx_expected_burst_id != pkt.burst_id) {
            node->rx_expected_burst_id = pkt.burst_id;
            node->rx_burst_bitmap = 0u;
        }

        bool dup = false;
        bool full_bundle = false;
        /* V2 DATA has no original UTC field. Never substitute receiver uptime. */
        if (ltv_store_ingest_burst_frame(node->store, &pkt, 0u,
                                         &dup, &full_bundle)) {
            node->rx_burst_bitmap |= (1u << pkt.slot_idx);
            node->data_packets_rx++;
        }
        node->state_deadline_us = now_us + 800000ull; /* Reset inter-packet burst guard */

        if (pkt.end_of_burst) {
            bool have_reply_data = (node->burst_rounds_done == 0u) &&
                                   (ltv_store_plan_burst(node->store, node->peer_id,
                                                         &node->peer_inventory, 1u,
                                                         node->planned_indices) > 0u);
            node->burst_rounds_done++;
            send_sack_for_rx_burst(node, have_reply_data, now_us);
        }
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

        node->sacks_rx++;
        /* V2's keyed mixing and current handshake cannot authenticate
         * gateway custody. Do not accept destructive custody from any peer,
         * including unpatched V2 nodes. A volatile SACK is not delivery. */
        (void)ltv_store_apply_sack(node->store, node->peer_id,
                                   node->planned_indices, node->planned_count,
                                   sack.rx_bitmap, false);

        /* Adapt SF / BW / TX power based on SACK feedback */
        if (node->cfg.adr_enabled && sack.recommended_sf >= 7u && sack.recommended_sf <= 12u) {
            uint8_t rx_ok = popcount32(sack.rx_bitmap);
            uint8_t loss_pct = (node->planned_count > 0u && rx_ok <= node->planned_count)
                                   ? (uint8_t)(((node->planned_count - rx_ok) * 100u) / node->planned_count)
                                   : 0u;
            ltv_lora_modulation_t new_mod = node->session_mod;
            ltv_adr_recommend(&node->cfg.band_plan, sack.last_rssi_dbm, sack.last_snr_db,
                              loss_pct, node->radio->board.max_tx_power_dbm, &new_mod);
            if (new_mod.sf != node->session_mod.sf || new_mod.bw_khz != node->session_mod.bw_khz) {
                node->adr_profile_switches++;
            }
            node->session_mod = new_mod;
        }

        node->burst_rounds_done++;
        if ((sack.sack_flags & LTV_SACK_FLAG_TURN_HANDOFF) != 0u) {
            /* Peer is now bursting its own records back to us! */
            switch_to_session_channel(node);
            (void)node->radio->start_rx_continuous(node->radio);
            node->rx_burst_bitmap = 0u;
            node->state = LTV_FSM_BURST_RX;
            node->state_deadline_us = now_us + 4500000ull;
        } else if (node->burst_rounds_done < 6u &&
                   ltv_store_plan_burst(node->store, node->peer_id, &node->peer_inventory,
                                        node->cfg.max_burst_packets, node->planned_indices) > 0u) {
            /* Continue pouring more bursts (or selectively retransmitting missed bits == 0!) while contact holds */
            start_data_burst_tx(node, now_us);
        } else {
            return_to_discovery(node, now_us);
        }
    }
}

void ltv_dtn_node_tick(ltv_dtn_node_t *node, uint64_t now_us)
{
    if (!node) {
        return;
    }

    /* Drain any received frames from radio FIFO */
    for (int iter = 0; iter < 36; ++iter) {
        uint8_t rx_buf[LTV_LORA_MAX_PAYLOAD_BYTES];
        ltv_rx_result_t rx_res;
        ltv_radio_status_t st = node->radio->poll_rx(node->radio, rx_buf, sizeof(rx_buf), &rx_res);
        if (st != LTV_RADIO_OK || !rx_res.packet_received) {
            break;
        }
        handle_rx_packet(node, rx_buf, rx_res.length, rx_res.rssi_dbm, rx_res.snr_db, now_us);
    }

    /* Check active burst slot transmission, timeouts & periodic discovery beacon */
    if (node->state == LTV_FSM_BURST_TX) {
        step_data_burst_tx_one_slot(node, now_us);
    } else if (node->state == LTV_FSM_DISCOVERY_LISTEN) {
        if (now_us >= node->next_beacon_us) {
            (void)ltv_dtn_node_send_beacon(node, now_us);
        }
    } else if (node->state == LTV_FSM_BURST_RX && now_us >= node->state_deadline_us) {
        /* If last packet of burst was dropped (so end_of_burst flag missed), still SACK partial bitmap! */
        if (node->rx_burst_bitmap != 0u) {
            send_sack_for_rx_burst(node, false, now_us);
        } else {
            return_to_discovery(node, now_us);
        }
    } else if (now_us >= node->state_deadline_us) {
        return_to_discovery(node, now_us);
    }
}
