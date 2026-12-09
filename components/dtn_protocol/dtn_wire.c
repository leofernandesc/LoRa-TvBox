#include "dtn_wire.h"
#include <string.h>

static void put_u16_be(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFFu);
}

static uint16_t get_u16_be(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static void put_u32_be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static uint32_t get_u32_be(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) |
           (uint32_t)p[3];
}

static uint32_t hash_mix32(uint32_t h)
{
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    h ^= h >> 16;
    return h;
}

static void bloom_hashes(uint16_t origin_id, uint32_t seq, uint8_t frag_idx,
                         uint16_t out_bits[3])
{
    uint32_t key1 = ((uint32_t)origin_id << 16) ^ seq ^ ((uint32_t)frag_idx * 0x9E3779B9u);
    uint32_t h1 = hash_mix32(key1 ^ 0x243F6A88u);
    uint32_t h2 = hash_mix32(key1 ^ 0xB7E15162u);
    uint16_t total_bits = (uint16_t)(LTV_DTN_BLOOM_BYTES * 8u);
    out_bits[0] = (uint16_t)(h1 % total_bits);
    out_bits[1] = (uint16_t)((h1 + h2) % total_bits);
    out_bits[2] = (uint16_t)((h1 + 2u * h2 + 7u) % total_bits);
}

void ltv_inventory_clear(ltv_inventory_summary_t *inv)
{
    if (inv) {
        memset(inv, 0, sizeof(*inv));
    }
}

void ltv_inventory_add_item(ltv_inventory_summary_t *inv, uint16_t origin_id,
                            uint32_t bundle_seq, uint8_t frag_idx)
{
    if (!inv) {
        return;
    }
    uint16_t bits[3];
    bloom_hashes(origin_id, bundle_seq, frag_idx, bits);
    for (int i = 0; i < 3; ++i) {
        inv->bloom[bits[i] >> 3] |= (uint8_t)(1u << (bits[i] & 7u));
    }
}

bool ltv_inventory_probably_has(const ltv_inventory_summary_t *inv, uint16_t origin_id,
                                uint32_t bundle_seq, uint8_t frag_idx, uint8_t frag_total)
{
    if (!inv) {
        return false;
    }
    /* Check exact contiguous watermark first for unfragmented bundles */
    if (frag_total <= 1u) {
        for (uint8_t i = 0; i < inv->watermark_count && i < LTV_DTN_MAX_WATERMARKS; ++i) {
            if (inv->watermarks[i].origin_id == origin_id &&
                bundle_seq <= inv->watermarks[i].contig_seq) {
                return true;
            }
        }
    }
    /* Check 512-bit Bloom filter */
    uint16_t bits[3];
    bloom_hashes(origin_id, bundle_seq, frag_idx, bits);
    for (int i = 0; i < 3; ++i) {
        if ((inv->bloom[bits[i] >> 3] & (uint8_t)(1u << (bits[i] & 7u))) == 0u) {
            return false;
        }
    }
    return true;
}

uint32_t ltv_compute_sack_mac(const uint8_t psk[16], uint16_t session_id,
                              uint16_t responder_id, uint8_t burst_id,
                              uint8_t sack_flags, uint32_t rx_bitmap)
{
    /* SipHash/FNV-inspired keyed mixing over PSK + SACK fields for anti-forgery */
    uint32_t acc = 0x811C9DC5u;
    if (psk) {
        for (size_t i = 0; i < 16u; ++i) {
            acc ^= psk[i];
            acc = hash_mix32(acc);
        }
    }
    acc ^= session_id;
    acc = hash_mix32(acc);
    acc ^= responder_id;
    acc = hash_mix32(acc);
    acc ^= ((uint32_t)burst_id << 8) | sack_flags;
    acc = hash_mix32(acc);
    acc ^= rx_bitmap;
    return hash_mix32(acc);
}

static bool write_common_hdr(uint8_t *out, size_t cap, size_t needed, uint8_t pkt_type)
{
    if (!out || cap < needed) {
        return false;
    }
    out[0] = LTV_DTN_MAGIC;
    out[1] = (uint8_t)((LTV_DTN_VERSION << 4) | (pkt_type & 0x0Fu));
    return true;
}

uint8_t ltv_wire_peek_type(const uint8_t *buf, size_t len)
{
    if (!buf || len < 2u || buf[0] != LTV_DTN_MAGIC) {
        return 0u;
    }
    if ((buf[1] >> 4) != LTV_DTN_VERSION) {
        return 0u;
    }
    return (uint8_t)(buf[1] & 0x0Fu);
}

size_t ltv_encode_beacon(const ltv_beacon_frame_t *f, uint8_t *out, size_t cap)
{
    const size_t needed = 17u;
    if (!f || !write_common_hdr(out, cap, needed, LTV_PKT_BEACON)) {
        return 0u;
    }
    put_u16_be(&out[2], f->src_id);
    out[4] = f->role;
    out[5] = f->capabilities;
    out[6] = (uint8_t)f->tx_power_dbm;
    put_u16_be(&out[7], f->urgent_bundles);
    put_u16_be(&out[9], f->total_bundles);
    put_u32_be(&out[11], f->inventory_digest);
    put_u16_be(&out[15], f->scheduled_peer_id);
    return needed;
}

bool ltv_decode_beacon(const uint8_t *in, size_t len, ltv_beacon_frame_t *out)
{
    if (!out || len != 17u || ltv_wire_peek_type(in, len) != LTV_PKT_BEACON) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->src_id = get_u16_be(&in[2]);
    out->role = in[4];
    out->capabilities = in[5];
    out->tx_power_dbm = (int8_t)in[6];
    out->urgent_bundles = get_u16_be(&in[7]);
    out->total_bundles = get_u16_be(&in[9]);
    out->inventory_digest = get_u32_be(&in[11]);
    out->scheduled_peer_id = get_u16_be(&in[15]);
    return out->src_id != 0u && out->role <= LTV_ROLE_GATEWAY_FIXED &&
        out->urgent_bundles <= out->total_bundles;
}

static uint8_t encode_bw_code(uint16_t bw_khz)
{
    return (bw_khz == 500u) ? 2u : ((bw_khz == 250u) ? 1u : 0u);
}

static uint16_t decode_bw_code(uint8_t code)
{
    return (code == 2u) ? 500u : ((code == 1u) ? 250u : 125u);
}

size_t ltv_encode_handshake(const ltv_handshake_frame_t *f, uint8_t *out, size_t cap)
{
    if (!f || (f->pkt_type != LTV_PKT_HS_OFFER && f->pkt_type != LTV_PKT_HS_ACCEPT)) {
        return 0u;
    }
    uint8_t wm_cnt = f->inventory.watermark_count;
    if (wm_cnt > LTV_DTN_MAX_WATERMARKS) {
        wm_cnt = LTV_DTN_MAX_WATERMARKS;
    }
    size_t needed = 15u + (size_t)wm_cnt * 6u + LTV_DTN_BLOOM_BYTES;
    if (needed > LTV_LORA_MAX_PAYLOAD_BYTES || !write_common_hdr(out, cap, needed, f->pkt_type)) {
        return 0u;
    }
    put_u16_be(&out[2], f->src_id);
    put_u16_be(&out[4], f->dst_id);
    put_u16_be(&out[6], f->session_id);
    out[8] = f->capabilities;
    out[9] = f->data_channel_idx;
    out[10] = f->negotiated_sf;
    out[11] = encode_bw_code(f->negotiated_bw_khz);
    out[12] = f->negotiated_cr_denom;
    out[13] = f->max_burst_packets;
    out[14] = wm_cnt;

    size_t pos = 15u;
    for (uint8_t i = 0; i < wm_cnt; ++i) {
        put_u16_be(&out[pos], f->inventory.watermarks[i].origin_id);
        put_u32_be(&out[pos + 2u], f->inventory.watermarks[i].contig_seq);
        pos += 6u;
    }
    memcpy(&out[pos], f->inventory.bloom, LTV_DTN_BLOOM_BYTES);
    pos += LTV_DTN_BLOOM_BYTES;
    return pos;
}

bool ltv_decode_handshake(const uint8_t *in, size_t len, ltv_handshake_frame_t *out)
{
    uint8_t t = ltv_wire_peek_type(in, len);
    if (!out || (t != LTV_PKT_HS_OFFER && t != LTV_PKT_HS_ACCEPT) || len < (15u + LTV_DTN_BLOOM_BYTES)) {
        return false;
    }
    uint8_t wm_cnt = in[14];
    if (wm_cnt > LTV_DTN_MAX_WATERMARKS || in[11] > 2u) {
        return false;
    }
    size_t expected = 15u + (size_t)wm_cnt * 6u + LTV_DTN_BLOOM_BYTES;
    if (len != expected) {
        return false;
    }

    memset(out, 0, sizeof(*out));
    out->pkt_type = t;
    out->src_id = get_u16_be(&in[2]);
    out->dst_id = get_u16_be(&in[4]);
    out->session_id = get_u16_be(&in[6]);
    out->capabilities = in[8];
    out->data_channel_idx = in[9];
    out->negotiated_sf = in[10];
    out->negotiated_bw_khz = decode_bw_code(in[11]);
    out->negotiated_cr_denom = in[12];
    out->max_burst_packets = in[13];
    if (!out->src_id || !out->dst_id || out->src_id == out->dst_id ||
        !out->session_id || out->negotiated_sf < 7u || out->negotiated_sf > 12u ||
        out->negotiated_cr_denom < 5u || out->negotiated_cr_denom > 8u ||
        !out->max_burst_packets || out->max_burst_packets > LTV_DTN_MAX_BURST_SLOTS)
        return false;
    out->inventory.watermark_count = wm_cnt;

    size_t pos = 15u;
    for (uint8_t i = 0; i < wm_cnt; ++i) {
        out->inventory.watermarks[i].origin_id = get_u16_be(&in[pos]);
        out->inventory.watermarks[i].contig_seq = get_u32_be(&in[pos + 2u]);
        pos += 6u;
    }
    memcpy(out->inventory.bloom, &in[pos], LTV_DTN_BLOOM_BYTES);
    return true;
}

size_t ltv_encode_data_burst(const ltv_data_burst_frame_t *f, uint8_t *out, size_t cap)
{
    if (!f || !f->session_id || !f->burst_id || !f->origin_id || !f->bundle_seq ||
        f->slot_idx >= LTV_DTN_MAX_BURST_SLOTS || f->priority > LTV_PRIO_LARGE_FRAGMENT ||
        f->payload_len > LTV_DTN_MAX_DATA_PAYLOAD || !f->frag_total ||
        f->frag_idx >= f->frag_total) {
        return 0u;
    }
    size_t needed = LTV_DTN_DATA_HDR_BYTES + (size_t)f->payload_len;
    if (!write_common_hdr(out, cap, needed, LTV_PKT_DATA_BURST)) {
        return 0u;
    }
    put_u16_be(&out[2], f->session_id);
    out[4] = f->burst_id;
    out[5] = (uint8_t)(((f->slot_idx & 0x1Fu) << 3) |
                       ((f->end_of_burst ? 1u : 0u) << 2) |
                       (f->priority & 0x03u));
    put_u16_be(&out[6], f->origin_id);
    put_u32_be(&out[8], f->bundle_seq);
    out[12] = f->frag_idx;
    out[13] = f->frag_total;
    out[14] = f->payload_len;
    if (f->payload_len > 0u) {
        memcpy(&out[15], f->payload, f->payload_len);
    }
    return needed;
}

bool ltv_decode_data_burst(const uint8_t *in, size_t len, ltv_data_burst_frame_t *out)
{
    if (!out || len < LTV_DTN_DATA_HDR_BYTES || ltv_wire_peek_type(in, len) != LTV_PKT_DATA_BURST) {
        return false;
    }
    uint8_t plen = in[14];
    if (plen > LTV_DTN_MAX_DATA_PAYLOAD || len != (LTV_DTN_DATA_HDR_BYTES + (size_t)plen)) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->session_id = get_u16_be(&in[2]);
    out->burst_id = in[4];
    out->slot_idx = (uint8_t)((in[5] >> 3) & 0x1Fu);
    out->end_of_burst = ((in[5] & 0x04u) != 0u);
    out->priority = (uint8_t)(in[5] & 0x03u);
    out->origin_id = get_u16_be(&in[6]);
    out->bundle_seq = get_u32_be(&in[8]);
    out->frag_idx = in[12];
    out->frag_total = in[13];
    out->payload_len = plen;
    if (!out->session_id || !out->burst_id || !out->origin_id ||
        !out->bundle_seq || !out->frag_total || out->frag_idx >= out->frag_total) {
        return false;
    }
    if (plen > 0u) {
        memcpy(out->payload, &in[15], plen);
    }
    return true;
}

size_t ltv_encode_empty_turn(uint16_t session, uint8_t burst, uint8_t *out, size_t cap)
{
    if (!session || !burst || !write_common_hdr(out, cap, 5u, LTV_PKT_EMPTY_TURN))
        return 0u;
    put_u16_be(&out[2], session);
    out[4] = burst;
    return 5u;
}

bool ltv_decode_empty_turn(const uint8_t *in, size_t len, uint16_t *session, uint8_t *burst)
{
    if (!session || !burst || len != 5u ||
        ltv_wire_peek_type(in, len) != LTV_PKT_EMPTY_TURN) return false;
    *session = get_u16_be(&in[2]);
    *burst = in[4];
    return *session != 0u && *burst != 0u;
}

size_t ltv_encode_sack(const ltv_sack_frame_t *f, uint8_t *out, size_t cap)
{
    const size_t needed = 21u;
    if (!f || !write_common_hdr(out, cap, needed, LTV_PKT_SACK)) {
        return 0u;
    }
    put_u16_be(&out[2], f->session_id);
    put_u16_be(&out[4], f->responder_id);
    out[6] = f->burst_id;
    out[7] = f->sack_flags;
    put_u32_be(&out[8], f->rx_bitmap);
    put_u16_be(&out[12], (uint16_t)f->last_rssi_dbm);
    out[14] = (uint8_t)f->last_snr_db;
    out[15] = (uint8_t)(((encode_bw_code(f->recommended_bw_khz) & 0x03u) << 6) |
                        (f->recommended_sf & 0x0Fu));
    out[16] = (uint8_t)f->recommended_tx_dbm;
    put_u32_be(&out[17], f->auth_mac_tag);
    return needed;
}

bool ltv_decode_sack(const uint8_t *in, size_t len, ltv_sack_frame_t *out)
{
    if (!out || len != 21u || ltv_wire_peek_type(in, len) != LTV_PKT_SACK) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->session_id = get_u16_be(&in[2]);
    out->responder_id = get_u16_be(&in[4]);
    out->burst_id = in[6];
    out->sack_flags = in[7];
    out->rx_bitmap = get_u32_be(&in[8]);
    out->last_rssi_dbm = (int16_t)get_u16_be(&in[12]);
    out->last_snr_db = (int8_t)in[14];
    out->recommended_bw_khz = decode_bw_code((uint8_t)((in[15] >> 6) & 0x03u));
    out->recommended_sf = (uint8_t)(in[15] & 0x0Fu);
    out->recommended_tx_dbm = (int8_t)in[16];
    out->auth_mac_tag = get_u32_be(&in[17]);
    return out->session_id != 0u && out->responder_id != 0u &&
        out->burst_id != 0u && (in[15] >> 6) <= 2u &&
        (in[15] & 0x30u) == 0u;
}
