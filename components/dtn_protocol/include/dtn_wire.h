#ifndef LTV_DTN_WIRE_H
#define LTV_DTN_WIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "lora_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LTV_DTN_MAGIC              0xD7u
#define LTV_DTN_VERSION            3u /* explicit turn and continuation semantics */
#define LTV_DTN_MAX_BURST_SLOTS    32u
#define LTV_DTN_BLOOM_BYTES        64u  /* 512-bit Bloom filter */
#define LTV_DTN_MAX_WATERMARKS     12u
#define LTV_DTN_DATA_HDR_BYTES     15u
#define LTV_DTN_MAX_DATA_PAYLOAD   (LTV_LORA_MAX_PAYLOAD_BYTES - LTV_DTN_DATA_HDR_BYTES) /* 240 bytes */

typedef enum {
    LTV_PKT_BEACON     = 1,
    LTV_PKT_HS_OFFER   = 2,
    LTV_PKT_HS_ACCEPT  = 3,
    LTV_PKT_DATA_BURST = 4,
    LTV_PKT_SACK       = 5,
    LTV_PKT_EMPTY_TURN = 6
} ltv_pkt_type_t;

typedef enum {
    LTV_ROLE_BOAT_MOBILE   = 0,
    LTV_ROLE_GATEWAY_FIXED = 1
} ltv_node_role_t;

typedef enum {
    LTV_PRIO_URGENT           = 0, /* P0: Emergency / short urgent control */
    LTV_PRIO_TELEMETRY_RECENT = 1, /* P1: Recent sensor/GPS chunks */
    LTV_PRIO_TELEMETRY_BULK   = 2, /* P2: Historical sensor/GPS chunks */
    LTV_PRIO_LARGE_FRAGMENT   = 3  /* P3: Multi-fragment large bundles */
} ltv_bundle_prio_t;

/* Capability flags */
#define LTV_CAP_BW500_FAST    0x01u
#define LTV_CAP_ADR_DYNAMIC   0x02u
#define LTV_CAP_FRAG_SUPPORT  0x04u
#define LTV_CAP_TVBOX_STORAGE 0x08u

/* SACK flags */
#define LTV_SACK_FLAG_VOLATILE_OK       0x01u
#define LTV_SACK_FLAG_DURABLE_TVBOX     0x02u
#define LTV_SACK_FLAG_GATEWAY_CUSTODY   0x04u /* Authorizes boat to purge confirmed records! */
#define LTV_SACK_FLAG_TURN_HANDOFF      0x08u
#define LTV_SACK_FLAG_SESSION_COMPLETE  0x10u
#define LTV_SACK_FLAG_CONTINUE          0x20u /* original sender retains turn */

typedef struct {
    uint16_t origin_id;
    uint32_t contig_seq; /* Receiver already holds all 1..contig_seq (single-frag) from origin */
} ltv_watermark_t;

typedef struct {
    uint8_t watermark_count;
    ltv_watermark_t watermarks[LTV_DTN_MAX_WATERMARKS];
    uint8_t bloom[LTV_DTN_BLOOM_BYTES];
} ltv_inventory_summary_t;

/* 1. DISCOVERY: Compact 20-byte Beacon */
typedef struct {
    uint16_t src_id;
    uint8_t role;               /* ltv_node_role_t */
    uint8_t capabilities;
    int8_t tx_power_dbm;
    uint16_t urgent_bundles;
    uint16_t total_bundles;
    uint32_t inventory_digest;  /* Fast skip if peers have identical inventory */
    uint16_t scheduled_peer_id; /* Optional Gateway TDMA coordinator grant (0 = open contention) */
} ltv_beacon_frame_t;

/* 2. HANDSHAKE: IDs, Capabilities, Negotiated Channel/RF & Inventory Summary */
typedef struct {
    uint8_t pkt_type; /* LTV_PKT_HS_OFFER or LTV_PKT_HS_ACCEPT */
    uint16_t src_id;
    uint16_t dst_id;
    uint16_t session_id;
    uint8_t capabilities;
    uint8_t data_channel_idx;
    uint8_t negotiated_sf;
    uint16_t negotiated_bw_khz;
    uint8_t negotiated_cr_denom;
    uint8_t max_burst_packets;
    ltv_inventory_summary_t inventory;
} ltv_handshake_frame_t;

/* 3. DATA BURST: 15-byte header + up to 240 bytes payload = 255 bytes max */
typedef struct {
    uint16_t session_id;
    uint8_t burst_id;
    uint8_t slot_idx;      /* 0..31 */
    bool end_of_burst;     /* True on final packet of current burst window */
    uint8_t priority;      /* ltv_bundle_prio_t (0..3) */
    uint16_t origin_id;    /* Original creator node ID (preserved across hops!) */
    uint32_t bundle_seq;   /* Monotonic bundle sequence at origin */
    uint8_t frag_idx;      /* 0 .. frag_total - 1 */
    uint8_t frag_total;    /* 1 for unfragmented, 2..255 for fragmented large messages */
    uint8_t payload_len;   /* 0..240 */
    uint8_t payload[LTV_DTN_MAX_DATA_PAYLOAD];
} ltv_data_burst_frame_t;

/* 4. SELECTIVE ACK: Bitmap confirmation + Link Quality Feedback + Authenticated Tag */
typedef struct {
    uint16_t session_id;
    uint16_t responder_id;
    uint8_t burst_id;
    uint8_t sack_flags;
    uint32_t rx_bitmap;         /* Bit k == 1 confirms slot_idx k of burst_id */
    int16_t last_rssi_dbm;
    int8_t last_snr_db;
    uint8_t recommended_sf;
    uint16_t recommended_bw_khz;
    int8_t recommended_tx_dbm;
    uint32_t auth_mac_tag;      /* PSK-keyed integrity tag protecting GATEWAY_CUSTODY */
} ltv_sack_frame_t;

/* Bloom Filter & Inventory Helpers */
void ltv_inventory_clear(ltv_inventory_summary_t *inv);
void ltv_inventory_add_item(ltv_inventory_summary_t *inv, uint16_t origin_id,
                            uint32_t bundle_seq, uint8_t frag_idx);
bool ltv_inventory_probably_has(const ltv_inventory_summary_t *inv, uint16_t origin_id,
                                uint32_t bundle_seq, uint8_t frag_idx, uint8_t frag_total);

/* Keyed MAC helper (PSK authentication for Gateway Custody ACKs) */
uint32_t ltv_compute_sack_mac(const uint8_t psk[16], uint16_t session_id,
                              uint16_t responder_id, uint8_t burst_id,
                              uint8_t sack_flags, uint32_t rx_bitmap);

/* Wire Serializers / Deserializers */
uint8_t ltv_wire_peek_type(const uint8_t *buf, size_t len);

size_t ltv_encode_beacon(const ltv_beacon_frame_t *f, uint8_t *out, size_t cap);
bool ltv_decode_beacon(const uint8_t *in, size_t len, ltv_beacon_frame_t *out);

size_t ltv_encode_handshake(const ltv_handshake_frame_t *f, uint8_t *out, size_t cap);
bool ltv_decode_handshake(const uint8_t *in, size_t len, ltv_handshake_frame_t *out);

size_t ltv_encode_data_burst(const ltv_data_burst_frame_t *f, uint8_t *out, size_t cap);
bool ltv_decode_data_burst(const uint8_t *in, size_t len, ltv_data_burst_frame_t *out);

/* Empty turn is a five-byte control frame, never a stored DATA record. */
size_t ltv_encode_empty_turn(uint16_t session, uint8_t burst, uint8_t *out, size_t cap);
bool ltv_decode_empty_turn(const uint8_t *in, size_t len, uint16_t *session, uint8_t *burst);

size_t ltv_encode_sack(const ltv_sack_frame_t *f, uint8_t *out, size_t cap);
bool ltv_decode_sack(const uint8_t *in, size_t len, ltv_sack_frame_t *out);

#ifdef __cplusplus
}
#endif

#endif /* LTV_DTN_WIRE_H */
