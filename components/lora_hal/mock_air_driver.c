#include "mock_air.h"
#include <string.h>

static uint32_t mock_next_rand(ltv_mock_air_medium_t *m)
{
    uint32_t x = m->prng_state ? m->prng_state : 0xA5A5F00Du;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    m->prng_state = x;
    return x;
}

static bool same_channel(const ltv_lora_modulation_t *a, const ltv_lora_modulation_t *b)
{
    return (a->freq_hz == b->freq_hz) &&
           (a->bw_khz == b->bw_khz) &&
           (a->sf == b->sf) &&
           (a->sync_word == b->sync_word);
}

void ltv_mock_air_init(ltv_mock_air_medium_t *medium, uint32_t seed)
{
    if (!medium) {
        return;
    }
    memset(medium, 0, sizeof(*medium));
    medium->prng_state = seed ? seed : 123456789u;
    for (size_t i = 0; i < LTV_MOCK_AIR_MAX_NODES; ++i) {
        for (size_t j = 0; j < LTV_MOCK_AIR_MAX_NODES; ++j) {
            medium->link_rssi_dbm[i][j] = -82;
            medium->link_snr_db[i][j] = 8;
            medium->loss_permille[i][j] = 0u;
        }
    }
}

void ltv_mock_air_set_link(ltv_mock_air_medium_t *medium, uint32_t a, uint32_t b,
                           int16_t rssi_dbm, int8_t snr_db, uint16_t loss_permille)
{
    if (!medium || a >= LTV_MOCK_AIR_MAX_NODES || b >= LTV_MOCK_AIR_MAX_NODES) {
        return;
    }
    medium->link_rssi_dbm[a][b] = rssi_dbm;
    medium->link_snr_db[a][b] = snr_db;
    medium->loss_permille[a][b] = loss_permille;
}

void ltv_mock_air_advance_us(ltv_mock_air_medium_t *medium, uint64_t delta_us)
{
    if (!medium) {
        return;
    }
    medium->clock_us += delta_us;
    /* Expire completed air frames */
    size_t keep = 0u;
    for (size_t i = 0; i < medium->in_air_count; ++i) {
        if (medium->in_air[i].end_us > medium->clock_us) {
            if (keep != i) {
                medium->in_air[keep] = medium->in_air[i];
            }
            keep++;
        }
    }
    medium->in_air_count = keep;
}

/* Keep registry of bound nodes per medium via static pointer list inside medium user slot */
static ltv_radio_hal_t *g_bound_hals[LTV_MOCK_AIR_MAX_NODES];

static ltv_radio_status_t mock_init(ltv_radio_hal_t *radio)
{
    ltv_mock_radio_node_t *n = (ltv_mock_radio_node_t *)radio->impl;
    n->initialized = true;
    n->rx_active = false;
    n->sleeping = false;
    n->rx_head = 0u;
    n->rx_count = 0u;
    return LTV_RADIO_OK;
}

static ltv_radio_status_t mock_configure(ltv_radio_hal_t *radio, const ltv_lora_modulation_t *mod)
{
    ltv_mock_radio_node_t *n = (ltv_mock_radio_node_t *)radio->impl;
    if (!n->initialized || !ltv_lora_validate_modulation(&radio->board, mod)) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }
    radio->active_mod = *mod;
    return LTV_RADIO_OK;
}

static ltv_radio_status_t mock_cad_check(ltv_radio_hal_t *radio, bool *channel_busy)
{
    ltv_mock_radio_node_t *n = (ltv_mock_radio_node_t *)radio->impl;
    ltv_mock_air_medium_t *m = n->medium;
    *channel_busy = false;
    for (size_t i = 0; i < m->in_air_count; ++i) {
        const ltv_mock_air_frame_t *f = &m->in_air[i];
        if (f->src_index != n->node_index &&
            f->start_us <= m->clock_us && f->end_us > m->clock_us &&
            same_channel(&f->mod, &radio->active_mod) &&
            m->link_rssi_dbm[f->src_index][n->node_index] > -128) {
            *channel_busy = true;
            m->total_cad_busy++;
            break;
        }
    }
    ltv_mock_air_advance_us(m, 400u);
    return LTV_RADIO_OK;
}

static ltv_radio_status_t mock_transmit(ltv_radio_hal_t *radio, const uint8_t *payload,
                                        uint8_t len, uint32_t timeout_ms)
{
    (void)timeout_ms;
    ltv_mock_radio_node_t *n = (ltv_mock_radio_node_t *)radio->impl;
    ltv_mock_air_medium_t *m = n->medium;
    if (!n->initialized || (!payload && len > 0u)) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }
    n->rx_active = false;
    n->sleeping = false;

    uint32_t toa_us = ltv_lora_time_on_air_us(&radio->active_mod, len);
    ltv_mock_air_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.src_index = n->node_index;
    frame.mod = radio->active_mod;
    frame.start_us = m->clock_us;
    frame.end_us = m->clock_us + toa_us;
    frame.len = len;
    if (len > 0u) {
        memcpy(frame.data, payload, len);
    }

    bool collided = false;
    for (size_t i = 0; i < m->in_air_count; ++i) {
        if (m->in_air[i].end_us > m->clock_us && same_channel(&m->in_air[i].mod, &frame.mod)) {
            collided = true;
            m->total_collisions++;
        }
    }

    if (m->in_air_count < LTV_MOCK_AIR_QUEUE_DEPTH) {
        m->in_air[m->in_air_count++] = frame;
    }
    m->total_transmissions++;

    /* Deliver to listening receivers on the same channel/SF/BW */
    for (size_t dst = 0; dst < m->node_count; ++dst) {
        if (dst == n->node_index || !g_bound_hals[dst]) {
            continue;
        }
        ltv_radio_hal_t *dst_hal = g_bound_hals[dst];
        ltv_mock_radio_node_t *dst_node = (ltv_mock_radio_node_t *)dst_hal->impl;
        if (!dst_node->rx_active || !same_channel(&dst_hal->active_mod, &frame.mod)) {
            continue;
        }
        /* Sensitivity threshold by SF & BW */
        int16_t min_sens = (int16_t)(-117 - 3 * ((int16_t)frame.mod.sf - 7) +
                                     ((frame.mod.bw_khz == 500u) ? 0 : ((frame.mod.bw_khz == 250u) ? -3 : -6)));
        int16_t rx_rssi = m->link_rssi_dbm[n->node_index][dst] + (int16_t)(frame.mod.tx_power_dbm - 14);
        if (rx_rssi < min_sens || collided) {
            continue;
        }
        uint16_t loss = m->loss_permille[n->node_index][dst];
        if (loss > 0u && (mock_next_rand(m) % 1000u) < loss) {
            continue;
        }
        if (dst_node->rx_count < LTV_MOCK_AIR_QUEUE_DEPTH) {
            size_t tail = (dst_node->rx_head + dst_node->rx_count) % LTV_MOCK_AIR_QUEUE_DEPTH;
            dst_node->rx_fifo[tail] = frame;
            dst_node->rx_count++;
        }
    }

    ltv_mock_air_advance_us(m, toa_us);
    return LTV_RADIO_OK;
}

static ltv_radio_status_t mock_start_rx(ltv_radio_hal_t *radio)
{
    ltv_mock_radio_node_t *n = (ltv_mock_radio_node_t *)radio->impl;
    n->rx_active = true;
    n->sleeping = false;
    return LTV_RADIO_OK;
}

static ltv_radio_status_t mock_poll_rx(ltv_radio_hal_t *radio, uint8_t *buf,
                                       size_t buf_cap, ltv_rx_result_t *out)
{
    ltv_mock_radio_node_t *n = (ltv_mock_radio_node_t *)radio->impl;
    ltv_mock_air_medium_t *m = n->medium;
    memset(out, 0, sizeof(*out));
    if (n->rx_count == 0u) {
        return LTV_RADIO_OK;
    }
    const ltv_mock_air_frame_t *f = &n->rx_fifo[n->rx_head];
    if (f->len > buf_cap) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }
    if (f->len > 0u && buf) {
        memcpy(buf, f->data, f->len);
    }
    out->packet_received = true;
    out->length = f->len;
    out->rssi_dbm = (int16_t)(m->link_rssi_dbm[f->src_index][n->node_index] +
                              (int16_t)(f->mod.tx_power_dbm - 14));
    out->snr_db = m->link_snr_db[f->src_index][n->node_index];
    n->rx_head = (n->rx_head + 1u) % LTV_MOCK_AIR_QUEUE_DEPTH;
    n->rx_count--;
    return LTV_RADIO_OK;
}

static ltv_radio_status_t mock_standby(ltv_radio_hal_t *radio)
{
    ltv_mock_radio_node_t *n = (ltv_mock_radio_node_t *)radio->impl;
    n->rx_active = false;
    n->sleeping = false;
    return LTV_RADIO_OK;
}

static ltv_radio_status_t mock_sleep(ltv_radio_hal_t *radio)
{
    ltv_mock_radio_node_t *n = (ltv_mock_radio_node_t *)radio->impl;
    n->rx_active = false;
    n->sleeping = true;
    return LTV_RADIO_OK;
}

ltv_radio_status_t ltv_mock_radio_bind(ltv_radio_hal_t *hal, ltv_mock_radio_node_t *node,
                                       ltv_mock_air_medium_t *medium,
                                       const ltv_board_config_t *board)
{
    if (!hal || !node || !medium || !board || medium->node_count >= LTV_MOCK_AIR_MAX_NODES) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }
    memset(hal, 0, sizeof(*hal));
    memset(node, 0, sizeof(*node));
    node->medium = medium;
    node->node_index = (uint32_t)medium->node_count;
    g_bound_hals[medium->node_count++] = hal;

    hal->impl = node;
    hal->board = *board;
    hal->init = mock_init;
    hal->configure = mock_configure;
    hal->cad_check = mock_cad_check;
    hal->transmit = mock_transmit;
    hal->start_rx_continuous = mock_start_rx;
    hal->poll_rx = mock_poll_rx;
    hal->standby = mock_standby;
    hal->sleep = mock_sleep;
    return LTV_RADIO_OK;
}
