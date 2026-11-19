#ifndef LTV_LINK_SESSION_H
#define LTV_LINK_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "link_transport.h"

#define LTV_LINK_SESSION_REPLY_DELAY_US 100000u
#define LTV_LINK_SESSION_PONG_TIMEOUT_US 2000000u
#define LTV_LINK_SESSION_ACK_TIMEOUT_US LTV_LINK_SESSION_PONG_TIMEOUT_US

typedef enum {
    LTV_LINK_SESSION_INITIATOR = 1,
    LTV_LINK_SESSION_RESPONDER = 2
} ltv_link_session_role_t;

typedef enum {
    LTV_LINK_SESSION_PING_PONG = 0,
    LTV_LINK_SESSION_DATA_ACK,
    LTV_LINK_SESSION_DATA_DURABLE_ACK
} ltv_link_session_exchange_t;

typedef enum {
    LTV_LINK_SESSION_IDLE = 0,
    LTV_LINK_SESSION_ARMED,
    LTV_LINK_SESSION_WAIT_STORAGE,
    LTV_LINK_SESSION_RESPONSE_DELAY,
    LTV_LINK_SESSION_TX_ACTIVE,
    LTV_LINK_SESSION_WAIT_PONG,
    LTV_LINK_SESSION_WAIT_ACK,
    LTV_LINK_SESSION_COMPLETE,
    LTV_LINK_SESSION_TIMEOUT,
    LTV_LINK_SESSION_ABORTED,
    LTV_LINK_SESSION_ERROR
} ltv_link_session_state_t;

typedef enum {
    LTV_LINK_SESSION_RX_NONE = 0,
    LTV_LINK_SESSION_RX_PING_ACCEPTED,
    LTV_LINK_SESSION_RX_PONG_ACCEPTED,
    LTV_LINK_SESSION_RX_DATA_ACCEPTED,
    LTV_LINK_SESSION_RX_ACK_ACCEPTED,
    LTV_LINK_SESSION_RX_DURABLE_ACK_ACCEPTED,
    LTV_LINK_SESSION_RX_DUPLICATE,
    LTV_LINK_SESSION_RX_REJECT_CRC,
    LTV_LINK_SESSION_RX_REJECT_LENGTH,
    LTV_LINK_SESSION_RX_REJECT_FRAME,
    LTV_LINK_SESSION_RX_REJECT_VERSION,
    LTV_LINK_SESSION_RX_REJECT_TYPE,
    LTV_LINK_SESSION_RX_REJECT_PEER,
    LTV_LINK_SESSION_RX_REJECT_SEQUENCE,
    LTV_LINK_SESSION_RX_REJECT_NONCE,
    LTV_LINK_SESSION_RX_REJECT_DESTINATION,
    LTV_LINK_SESSION_RX_REJECT_MESSAGE_ID,
    LTV_LINK_SESSION_RX_REJECT_STATE,
    LTV_LINK_SESSION_RX_RADIO_ERROR,
    LTV_LINK_SESSION_RX_INVALID_EVENT
} ltv_link_session_rx_result_t;

typedef enum {
    LTV_LINK_SESSION_ACTION_NONE = 0,
    LTV_LINK_SESSION_ACTION_SEND_PONG,
    LTV_LINK_SESSION_ACTION_SEND_ACK,
    LTV_LINK_SESSION_ACTION_SEND_DURABLE_ACK
} ltv_link_session_action_t;

typedef struct {
    ltv_link_session_role_t role;
    ltv_link_session_exchange_t exchange;
    ltv_link_session_state_t state;
    uint16_t local_id;
    uint16_t expected_peer_id;
    uint32_t nonce;
    uint32_t sequence;
    uint16_t message_origin_id;
    uint16_t message_destination_id;
    uint8_t request_payload_len;
    uint8_t request_payload[LTV_LINK_PAYLOAD_MAX];
    uint64_t deadline_us;
    uint32_t tx_attempts;
    uint32_t accepted_rx;
    uint32_t duplicate_rx;
    uint32_t rejected_crc;
    uint32_t rejected_length;
    uint32_t rejected_frame;
    uint32_t rejected_version;
    uint32_t rejected_type;
    uint32_t rejected_peer;
    uint32_t rejected_sequence;
    uint32_t rejected_nonce;
    uint32_t rejected_destination;
    uint32_t rejected_message_id;
    uint32_t rejected_state;
    bool authorization_armed;
    bool initialized;
} ltv_link_session_t;

bool ltv_link_session_init(ltv_link_session_t *session,
                           ltv_link_session_role_t role,
                           uint16_t local_id, uint16_t expected_peer_id);
bool ltv_link_session_init_data_ack(ltv_link_session_t *session,
                                    ltv_link_session_role_t role,
                                    uint16_t local_id,
                                    uint16_t expected_peer_id);
bool ltv_link_session_init_data_durable_ack(
    ltv_link_session_t *session, ltv_link_session_role_t role,
    uint16_t local_id, uint16_t expected_peer_id);
/* ARM is responder-only and has an explicit receive-window deadline. */
bool ltv_link_session_arm(ltv_link_session_t *session, uint64_t now_us,
                          uint64_t arm_timeout_us);
/* START creates exactly one PING packet and consumes the initiator attempt. */
bool ltv_link_session_start(ltv_link_session_t *session, uint32_t nonce,
                            ltv_link_packet_t *ping);
/* Starts the one DATA attempt; message ID is (local_id, sequence). */
bool ltv_link_session_start_data_ack(ltv_link_session_t *session,
                                     uint16_t destination_id,
                                     uint32_t sequence,
                                     const uint8_t *content,
                                     size_t content_len,
                                     ltv_link_packet_t *data);
bool ltv_link_session_start_data_durable_ack(
    ltv_link_session_t *session, uint16_t destination_id, uint32_t sequence,
    const uint8_t *content, size_t content_len, ltv_link_packet_t *data);
/* CRC, frame bounds, codec fields, peer, sequence, type and nonce are checked. */
ltv_link_session_rx_result_t ltv_link_session_receive(
    ltv_link_session_t *session, const ltv_radio_event_t *event,
    uint64_t now_us);
/* In the durable exchange poll cannot create a positive ACK until the
 * responder reports the result of synchronous storage. */
bool ltv_link_session_storage_complete(ltv_link_session_t *session,
                                       bool persisted, uint64_t now_us);
/* Emits the sole response only after all exchange-specific gates. */
ltv_link_session_action_t ltv_link_session_poll(
    ltv_link_session_t *session, uint64_t now_us, ltv_link_packet_t *pong);
/* Call only after physical TxDone and the radio has returned to RX. */
bool ltv_link_session_tx_done(ltv_link_session_t *session, uint64_t now_us);
/* A failed physical attempt consumes the session; there is no retry path. */
bool ltv_link_session_tx_failed(ltv_link_session_t *session, bool timed_out);
bool ltv_link_session_abort(ltv_link_session_t *session);
bool ltv_link_session_is_terminal(const ltv_link_session_t *session);

#endif
