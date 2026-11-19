#ifndef LTV_LINK_PACKET_H
#define LTV_LINK_PACKET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Experimental point-to-point frame only. NOT the eventual DTN record ID or
 * an authenticated boat/gateway acknowledgement. LoRa modem CRC is separate.
 * 0-1 magic 'LT'; 2 version; 3 type; 4-5 sender; 6-9 sequence;
 * 10 payload length; 11.. payload bytes. Network byte order throughout.
 */
#define LTV_LINK_VERSION 1u
#define LTV_LINK_TYPE_PING 1u
#define LTV_LINK_TYPE_PONG 2u
#define LTV_LINK_TYPE_DATA 3u
#define LTV_LINK_TYPE_ACK 4u
#define LTV_LINK_TYPE_ACK_DURABLE 5u
#define LTV_LINK_HEADER_BYTES 11u
#define LTV_LINK_PAYLOAD_MAX 32u
#define LTV_LINK_FRAME_MAX (LTV_LINK_HEADER_BYTES + LTV_LINK_PAYLOAD_MAX)
#define LTV_LINK_SESSION_NONCE_BYTES 4u
#define LTV_LINK_SESSION_PAYLOAD_BYTES (4u + LTV_LINK_SESSION_NONCE_BYTES)
#define LTV_LINK_DATA_DESTINATION_BYTES 2u
#define LTV_LINK_DATA_CONTENT_MAX \
    (LTV_LINK_PAYLOAD_MAX - LTV_LINK_DATA_DESTINATION_BYTES)
#define LTV_LINK_ACK_PAYLOAD_BYTES 2u

typedef struct {
    uint8_t type;
    uint16_t sender_id;
    uint32_t sequence;
    uint8_t payload_len;
    uint8_t payload[LTV_LINK_PAYLOAD_MAX];
} ltv_link_packet_t;

/* DATA wire payload: destination_id (u16 BE), then application bytes.
 * The outer frame payload_len makes content_len = payload_len - 2; no second
 * length field is serialized. Message ID and origin reuse sequence/sender_id. */
typedef struct {
    uint16_t destination_id;
    uint8_t content_len;
    uint8_t content[LTV_LINK_DATA_CONTENT_MAX];
} ltv_link_data_payload_t;

typedef enum {
    LTV_LINK_DECODE_OK = 0,
    LTV_LINK_DECODE_LENGTH,
    LTV_LINK_DECODE_MAGIC,
    LTV_LINK_DECODE_VERSION,
    LTV_LINK_DECODE_TYPE,
    LTV_LINK_DECODE_ID,
    LTV_LINK_DECODE_SEQUENCE
} ltv_link_decode_result_t;

bool ltv_link_packet_encode(const ltv_link_packet_t *packet,
                            uint8_t *out, size_t capacity, size_t *written);
ltv_link_decode_result_t ltv_link_packet_decode(const uint8_t *bytes,
                                               size_t length,
                                               ltv_link_packet_t *packet);

/* Experimental session payload: ASCII PING/PONG + nonzero uint32 nonce BE.
 * The nonce correlates one bench exchange; it is not authentication. */
bool ltv_link_session_payload_encode(uint8_t type, uint32_t nonce,
                                     uint8_t out[LTV_LINK_SESSION_PAYLOAD_BYTES]);
bool ltv_link_session_payload_decode(uint8_t type, const uint8_t *payload,
                                     size_t length, uint32_t *nonce);

bool ltv_link_data_payload_encode(uint16_t destination_id,
                                  const uint8_t *content, size_t content_len,
                                  uint8_t *out, size_t capacity,
                                  uint8_t *payload_len);
bool ltv_link_data_payload_decode(const uint8_t *payload, size_t payload_len,
                                  ltv_link_data_payload_t *data);

/* ACK and ACK_DURABLE reference DATA message ID (data_origin_id, sequence).
 * Their wire formats are identical; the distinct frame type preserves the
 * old volatile-RAM ACK meaning. ACK_DURABLE is sent only after durable commit. */
bool ltv_link_ack_payload_encode(uint16_t data_origin_id,
                                 uint8_t out[LTV_LINK_ACK_PAYLOAD_BYTES]);
bool ltv_link_ack_payload_decode(const uint8_t *payload, size_t payload_len,
                                 uint16_t *data_origin_id);

typedef struct {
    uint16_t expected_peer_id;
    bool has_sequence;
    uint32_t last_sequence;
    uint32_t accepted;
    uint32_t duplicate_or_old;
    uint32_t skipped_sequences;
} ltv_link_tracker_t;

typedef enum {
    LTV_LINK_TRACK_ACCEPTED = 0,
    LTV_LINK_TRACK_DUPLICATE_OR_OLD,
    LTV_LINK_TRACK_UNEXPECTED_PEER
} ltv_link_track_result_t;

ltv_link_track_result_t ltv_link_tracker_observe(ltv_link_tracker_t *tracker,
                                               const ltv_link_packet_t *packet);
#endif
