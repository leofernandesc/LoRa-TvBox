#include "link_transport.h"
#ifndef LTV_BENCH_HOST_TX_SIM_ONLY
#error "host_link.c must only be compiled for native simulation"
#endif
#include <string.h>

static ltv_radio_result_t command(void *context, ltv_radio_command_t cmd,
                                   const uint8_t *bytes, size_t size)
{
    ltv_sim_radio_t *r = context;
    if (!r) return LTV_RADIO_INVALID;
    if (cmd == LTV_RADIO_SAFE) {
        r->pending = r->prepared = false;
        return r->fail_safe ? LTV_RADIO_IO : LTV_RADIO_OK;
    }
    if (cmd == LTV_RADIO_INIT) {
        if (r->pending) return LTV_RADIO_BUSY;
        r->initialized = !r->fail_init;
        r->prepared = false;
        return r->initialized ? LTV_RADIO_OK : LTV_RADIO_IO;
    }
    if (!r->initialized) return LTV_RADIO_INVALID;
    if (r->pending) return LTV_RADIO_BUSY;
    if (cmd == LTV_RADIO_PREPARE) {
        if (!bytes || size < LTV_LINK_HEADER_BYTES || size > sizeof(r->bytes))
            return LTV_RADIO_INVALID;
        memcpy(r->bytes, bytes, size); r->length = size; r->prepared = true;
        return LTV_RADIO_OK;
    }
    if (cmd != LTV_RADIO_SEND || !r->prepared) return LTV_RADIO_INVALID;
    if (r->fail_send) return LTV_RADIO_IO;
    r->pending = true; r->prepared = false; ++r->sent;
    return LTV_RADIO_OK;
}
ltv_radio_port_t ltv_sim_radio_port(ltv_sim_radio_t *r)
{
    return (ltv_radio_port_t){r, true, command};
}
ltv_radio_result_t ltv_sim_radio_complete(ltv_sim_radio_t *r, ltv_radio_event_t *e)
{
    if (!r || !e || !r->pending) return LTV_RADIO_INVALID;
    *e = (ltv_radio_event_t){.kind=LTV_EVENT_RX, .length=r->length,
                           .crc_ok=true, .simulated=true, .rssi_q4=-400, .snr_q4=28};
    memcpy(e->bytes, r->bytes, r->length); r->pending = false;
    return LTV_RADIO_OK;
}
static ltv_radio_result_t safe(ltv_sim_link_t *l)
{
    ltv_radio_result_t ret = l->port.command(l->port.context,LTV_RADIO_SAFE,NULL,0);
    if (ret != LTV_RADIO_OK) ++l->backend_errors;
    return ret;
}
bool ltv_sim_link_init(ltv_sim_link_t *l, ltv_radio_port_t p,
                        const ltv_bench_tx_plan_t *plan, uint16_t peer)
{
    if (!l) return false;
    *l = (ltv_sim_link_t){.port=p, .rx={.expected_peer_id=peer}};
    if (!ltv_bench_tx_fsm_init(&l->tx, plan) || !peer || !p.command) return false;
    l->initialized = p.command(p.context,LTV_RADIO_INIT,NULL,0) == LTV_RADIO_OK;
    if (!l->initialized) { ++l->backend_errors; (void)safe(l); }
    return l->initialized;
}
bool ltv_sim_link_begin(ltv_sim_link_t *l, uint32_t now)
{
    return l && l->initialized && l->port.host_simulation &&
           ltv_bench_tx_fsm_sim_begin(&l->tx, now);
}
ltv_radio_result_t ltv_sim_link_abort(ltv_sim_link_t *l)
{
    if (!l || !l->port.command) return LTV_RADIO_INVALID;
    if (l->tx.state != LTV_TX_COMPLETE && l->tx.state != LTV_TX_TIMEOUT &&
        l->tx.state != LTV_TX_ABORTED) {
        l->tx.state = LTV_TX_ABORTED; ++l->aborts;
    }
    return safe(l); /* Idempotent even before begin; failures stay visible. */
}
ltv_radio_result_t ltv_sim_link_step(ltv_sim_link_t *l, uint32_t now)
{
    if (!l || !l->initialized) return LTV_RADIO_INVALID;
    ltv_bench_tx_state_t before = l->tx.state;
    ltv_bench_tx_fsm_tick(&l->tx, now);
    if (l->tx.state == LTV_TX_TIMEOUT && before != LTV_TX_TIMEOUT) {
        ++l->timeouts; return safe(l);
    }
    if (l->tx.state != LTV_TX_READY) return LTV_RADIO_OK;
    if (!l->port.host_simulation) return LTV_RADIO_UNSUPPORTED;
    uint8_t bytes[LTV_LINK_FRAME_MAX]; size_t n = 0;
    if (!ltv_bench_tx_frame(&l->tx.plan,l->tx.issued,bytes,sizeof(bytes),&n)) {
        (void)ltv_sim_link_abort(l); return LTV_RADIO_INVALID;
    }
    ltv_radio_result_t ret = l->port.command(l->port.context,LTV_RADIO_PREPARE,bytes,n);
    if (ret == LTV_RADIO_OK)
        ret = l->port.command(l->port.context,LTV_RADIO_SEND,NULL,0);
    if (ret != LTV_RADIO_OK) {
        ++l->backend_errors; (void)ltv_sim_link_abort(l); return ret;
    }
    if (!ltv_bench_tx_fsm_sim_issue(&l->tx,now)) {
        (void)ltv_sim_link_abort(l); return LTV_RADIO_INVALID;
    }
    return LTV_RADIO_OK;
}
bool ltv_sim_link_event(ltv_sim_link_t *l, const ltv_radio_event_t *e, uint32_t now)
{
    if (!l || !e || !l->initialized) return false;
    if (!e->simulated) { ++l->invalid_events; return false; }
    if (e->kind == LTV_EVENT_RX) {
        ++l->delivered;
        if (!e->crc_ok) { ++l->crc_errors; return false; }
        ltv_link_packet_t packet;
        if (e->length > sizeof(e->bytes) ||
            ltv_link_packet_decode(e->bytes,e->length,&packet) != LTV_LINK_DECODE_OK) {
            ++l->malformed; return false;
        }
        ltv_link_track_result_t ret = ltv_link_tracker_observe(&l->rx,&packet);
        if (ret == LTV_LINK_TRACK_UNEXPECTED_PEER) ++l->unexpected_peer;
        return ret == LTV_LINK_TRACK_ACCEPTED;
    }
    if (e->kind == LTV_EVENT_DONE) {
        ltv_bench_tx_state_t before = l->tx.state;
        if (!ltv_bench_tx_fsm_on_done(&l->tx,now)) {
            ++l->invalid_events;
            if (l->tx.state == LTV_TX_TIMEOUT && before != LTV_TX_TIMEOUT) { ++l->timeouts; (void)safe(l); }
            return false;
        }
        if (l->tx.state == LTV_TX_COMPLETE && safe(l) != LTV_RADIO_OK) return false;
        return true;
    }
    if (e->kind == LTV_EVENT_ERROR) {
        ++l->backend_errors; (void)ltv_sim_link_abort(l); return false;
    }
    if (e->kind == LTV_EVENT_TIMEOUT && l->tx.state == LTV_TX_WAIT_DONE) {
        l->tx.state = LTV_TX_TIMEOUT; ++l->timeouts; (void)safe(l); return false;
    }
    ++l->invalid_events; return false;
}
