#ifndef LTV_TVBOX_BRIDGE_H
#define LTV_TVBOX_BRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* High-speed binary bridge (COBS + CRC16-CCITT, 0x00 frame delimiter)
 * between ESP32 LoRa controller and repurposed Linux TV Box (Armbian + SQLite). */
#define LTV_TVB_MAX_BODY_BYTES 300u
#define LTV_TVB_MAX_RAW_FRAME  (4u + LTV_TVB_MAX_BODY_BYTES) /* type(1)+seq(1)+body+crc16(2) */
#define LTV_TVB_MAX_COBS_FRAME (LTV_TVB_MAX_RAW_FRAME + 4u)  /* + overhead + 0x00 delimiter */

typedef enum {
    LTV_TVB_MSG_PING             = 0x01,
    LTV_TVB_MSG_PONG             = 0x02,
    LTV_TVB_MSG_PUSH_TX_ITEM     = 0x10, /* TV Box -> ESP32: pre-stage priority bundle into Hot TX RAM */
    LTV_TVB_MSG_RX_INGEST_ITEM   = 0x11, /* ESP32 -> TV Box: persist received LoRa bundle in SQLite */
    LTV_TVB_MSG_STORAGE_ACK      = 0x12, /* TV Box -> ESP32: SQLite WAL commit confirmed */
    LTV_TVB_MSG_SACK_REPORT      = 0x13, /* ESP32 -> TV Box: notify peer replication or Gateway purge */
    LTV_TVB_MSG_CACHE_IMPORT     = 0x14,
    LTV_TVB_MSG_CACHE_ACK        = 0x15,
    LTV_TVB_MSG_DURABLE_INGEST   = 0x16,
    LTV_TVB_MSG_DURABLE_RECEIPT  = 0x17,
    LTV_TVB_MSG_RADIO_TELEMETRY  = 0x20  /* ESP32 -> TV Box: RSSI/SNR/burst link metrics */
} ltv_tvb_msg_type_t;

#define LTV_TVB_RECORD_HEADER_BYTES 13u
#define LTV_TVB_RECORD_PAYLOAD_MAX 240u
#define LTV_TVB_RECORD_MAX_BYTES (LTV_TVB_RECORD_HEADER_BYTES + LTV_TVB_RECORD_PAYLOAD_MAX)
typedef struct {
    uint16_t origin_id;
    uint32_t bundle_seq;
    uint8_t frag_idx, frag_total, priority;
    uint32_t created_at_s; /* Original UTC; zero means unknown */
    uint8_t payload_len;
    uint8_t payload[LTV_TVB_RECORD_PAYLOAD_MAX];
} ltv_tvb_record_t;
/* BE origin(2), seq(4), index(1), total(1), priority(1), UTC(4), payload.
 * ACK/receipt body: status (1=accepted, 0=rejected) + exact record. */
size_t ltv_tvb_encode_record(const ltv_tvb_record_t *r, uint8_t *out, size_t cap);
bool ltv_tvb_decode_record(const uint8_t *body, size_t len, ltv_tvb_record_t *r);

uint16_t ltv_crc16_ccitt(const uint8_t *data, size_t len);

/* Raw COBS encode/decode */
size_t ltv_cobs_encode(const uint8_t *input, size_t len, uint8_t *output, size_t out_cap);
size_t ltv_cobs_decode(const uint8_t *input, size_t len, uint8_t *output, size_t out_cap);

/* Frame pack/unpack: [msg_type (1B) | seq (1B) | body (0..300B) | crc16_be (2B)] -> COBS + 0x00 */
size_t ltv_tvb_pack_frame(uint8_t msg_type, uint8_t seq,
                          const uint8_t *body, size_t body_len,
                          uint8_t *out_wire, size_t out_cap);

bool ltv_tvb_unpack_frame(const uint8_t *in_wire, size_t wire_len,
                          uint8_t *out_msg_type, uint8_t *out_seq,
                          uint8_t *out_body, size_t body_cap, size_t *out_body_len);

#ifdef __cplusplus
}
#endif

#endif /* LTV_TVBOX_BRIDGE_H */
