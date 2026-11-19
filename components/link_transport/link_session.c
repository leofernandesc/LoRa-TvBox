#include "link_session.h"

#include <limits.h>
#include <string.h>

#include "link_packet.h"

#define SESSION_SEQUENCE 1u
#define SESSION_STORAGE_TIMEOUT_US 2000000u

static bool is_data_exchange(ltv_link_session_exchange_t exchange)
{
    return exchange == LTV_LINK_SESSION_DATA_ACK ||
           exchange == LTV_LINK_SESSION_DATA_DURABLE_ACK;
}

static uint64_t deadline_after(uint64_t now_us, uint64_t interval_us)
{
    return UINT64_MAX - now_us < interval_us ? UINT64_MAX : now_us + interval_us;
}

static bool session_init_mode(ltv_link_session_t *session,
                              ltv_link_session_role_t role,
                              uint16_t local_id, uint16_t expected_peer_id,
                              ltv_link_session_exchange_t exchange)
{
    if (session == NULL ||
        (role != LTV_LINK_SESSION_INITIATOR &&
         role != LTV_LINK_SESSION_RESPONDER) ||
        (exchange != LTV_LINK_SESSION_PING_PONG &&
         !is_data_exchange(exchange)) ||
        local_id == 0u || expected_peer_id == 0u ||
        local_id == expected_peer_id) return false;
    *session = (ltv_link_session_t){
        .role = role,
        .exchange = exchange,
        .state = LTV_LINK_SESSION_IDLE,
        .local_id = local_id,
        .expected_peer_id = expected_peer_id,
        .sequence = exchange == LTV_LINK_SESSION_PING_PONG ? SESSION_SEQUENCE : 0u,
        .initialized = true
    };
    return true;
}

bool ltv_link_session_init(ltv_link_session_t *session,
                           ltv_link_session_role_t role,
                           uint16_t local_id, uint16_t expected_peer_id)
{
    return session_init_mode(session, role, local_id, expected_peer_id,
                             LTV_LINK_SESSION_PING_PONG);
}

bool ltv_link_session_init_data_ack(ltv_link_session_t *session,
                                    ltv_link_session_role_t role,
                                    uint16_t local_id,
                                    uint16_t expected_peer_id)
{
    return session_init_mode(session, role, local_id, expected_peer_id,
                             LTV_LINK_SESSION_DATA_ACK);
}

bool ltv_link_session_init_data_durable_ack(
    ltv_link_session_t *session, ltv_link_session_role_t role,
    uint16_t local_id, uint16_t expected_peer_id)
{
    return session_init_mode(session, role, local_id, expected_peer_id,
                             LTV_LINK_SESSION_DATA_DURABLE_ACK);
}

bool ltv_link_session_is_terminal(const ltv_link_session_t *session)
{
    if (session == NULL || !session->initialized) return true;
    return session->state == LTV_LINK_SESSION_COMPLETE ||
           session->state == LTV_LINK_SESSION_TIMEOUT ||
           session->state == LTV_LINK_SESSION_ABORTED ||
           session->state == LTV_LINK_SESSION_ERROR;
}

bool ltv_link_session_arm(ltv_link_session_t *session, uint64_t now_us,
                          uint64_t arm_timeout_us)
{
    if (session == NULL || !session->initialized ||
        session->role != LTV_LINK_SESSION_RESPONDER ||
        session->state != LTV_LINK_SESSION_IDLE || arm_timeout_us == 0u) {
        return false;
    }
    session->authorization_armed = true;
    session->deadline_us = deadline_after(now_us, arm_timeout_us);
    session->state = LTV_LINK_SESSION_ARMED;
    return true;
}

bool ltv_link_session_start(ltv_link_session_t *session, uint32_t nonce,
                            ltv_link_packet_t *ping)
{
    if (session == NULL || ping == NULL || !session->initialized ||
        session->exchange != LTV_LINK_SESSION_PING_PONG ||
        session->role != LTV_LINK_SESSION_INITIATOR ||
        session->state != LTV_LINK_SESSION_IDLE || nonce == 0u) return false;
    *ping = (ltv_link_packet_t){
        .type = LTV_LINK_TYPE_PING,
        .sender_id = session->local_id,
        .sequence = SESSION_SEQUENCE,
        .payload_len = LTV_LINK_SESSION_PAYLOAD_BYTES
    };
    if (!ltv_link_session_payload_encode(ping->type, nonce, ping->payload)) {
        memset(ping, 0, sizeof(*ping));
        return false;
    }
    session->nonce = nonce;
    session->sequence = SESSION_SEQUENCE;
    session->message_origin_id = session->local_id;
    session->message_destination_id = session->expected_peer_id;
    session->tx_attempts = 1u;
    session->state = LTV_LINK_SESSION_TX_ACTIVE;
    return true;
}

static bool start_data_exchange(ltv_link_session_t *session,
                                ltv_link_session_exchange_t exchange,
                                uint16_t destination_id, uint32_t sequence,
                                const uint8_t *content, size_t content_len,
                                ltv_link_packet_t *data)
{
    if (session == NULL || data == NULL || !session->initialized ||
        session->exchange != exchange || !is_data_exchange(exchange) ||
        session->role != LTV_LINK_SESSION_INITIATOR ||
        session->state != LTV_LINK_SESSION_IDLE || sequence == 0u ||
        destination_id != session->expected_peer_id) return false;

    *data = (ltv_link_packet_t){
        .type = LTV_LINK_TYPE_DATA,
        .sender_id = session->local_id,
        .sequence = sequence
    };
    if (!ltv_link_data_payload_encode(destination_id, content, content_len,
                                      data->payload, sizeof(data->payload),
                                      &data->payload_len)) {
        memset(data, 0, sizeof(*data));
        return false;
    }
    session->sequence = sequence;
    session->message_origin_id = session->local_id;
    session->message_destination_id = destination_id;
    session->request_payload_len = data->payload_len;
    memcpy(session->request_payload, data->payload, data->payload_len);
    session->tx_attempts = 1u;
    session->state = LTV_LINK_SESSION_TX_ACTIVE;
    return true;
}

bool ltv_link_session_start_data_ack(ltv_link_session_t *session,
                                     uint16_t destination_id,
                                     uint32_t sequence,
                                     const uint8_t *content,
                                     size_t content_len,
                                     ltv_link_packet_t *data)
{
    return start_data_exchange(session, LTV_LINK_SESSION_DATA_ACK,
                               destination_id, sequence, content, content_len,
                               data);
}

bool ltv_link_session_start_data_durable_ack(
    ltv_link_session_t *session, uint16_t destination_id, uint32_t sequence,
    const uint8_t *content, size_t content_len, ltv_link_packet_t *data)
{
    return start_data_exchange(session, LTV_LINK_SESSION_DATA_DURABLE_ACK,
                               destination_id, sequence, content, content_len,
                               data);
}

static ltv_link_session_rx_result_t reject(ltv_link_session_t *session,
                                            ltv_link_session_rx_result_t result)
{
    switch (result) {
    case LTV_LINK_SESSION_RX_REJECT_CRC: ++session->rejected_crc; break;
    case LTV_LINK_SESSION_RX_REJECT_LENGTH: ++session->rejected_length; break;
    case LTV_LINK_SESSION_RX_REJECT_FRAME: ++session->rejected_frame; break;
    case LTV_LINK_SESSION_RX_REJECT_VERSION: ++session->rejected_version; break;
    case LTV_LINK_SESSION_RX_REJECT_TYPE: ++session->rejected_type; break;
    case LTV_LINK_SESSION_RX_REJECT_PEER: ++session->rejected_peer; break;
    case LTV_LINK_SESSION_RX_REJECT_SEQUENCE: ++session->rejected_sequence; break;
    case LTV_LINK_SESSION_RX_REJECT_NONCE: ++session->rejected_nonce; break;
    case LTV_LINK_SESSION_RX_REJECT_DESTINATION:
        ++session->rejected_destination; break;
    case LTV_LINK_SESSION_RX_REJECT_MESSAGE_ID:
        ++session->rejected_message_id; break;
    case LTV_LINK_SESSION_RX_REJECT_STATE: ++session->rejected_state; break;
    default: break;
    }
    return result;
}

static void expire_before_receive(ltv_link_session_t *session, uint64_t now_us)
{
    if ((session->state == LTV_LINK_SESSION_ARMED ||
         session->state == LTV_LINK_SESSION_WAIT_STORAGE ||
         session->state == LTV_LINK_SESSION_WAIT_PONG ||
         session->state == LTV_LINK_SESSION_WAIT_ACK) &&
        now_us >= session->deadline_us) {
        session->authorization_armed = false;
        session->state = LTV_LINK_SESSION_TIMEOUT;
    }
}

static uint8_t expected_rx_type(const ltv_link_session_t *session)
{
    if (is_data_exchange(session->exchange)) {
        if (session->role == LTV_LINK_SESSION_RESPONDER)
            return LTV_LINK_TYPE_DATA;
        return session->exchange == LTV_LINK_SESSION_DATA_DURABLE_ACK ?
               LTV_LINK_TYPE_ACK_DURABLE : LTV_LINK_TYPE_ACK;
    }
    return session->role == LTV_LINK_SESSION_RESPONDER ?
           LTV_LINK_TYPE_PING : LTV_LINK_TYPE_PONG;
}

static bool same_request_payload(const ltv_link_session_t *session,
                                 const ltv_link_packet_t *packet)
{
    return packet->sequence == session->sequence &&
           packet->sender_id == session->message_origin_id &&
           packet->payload_len == session->request_payload_len &&
           memcmp(packet->payload, session->request_payload,
                  packet->payload_len) == 0;
}

ltv_link_session_rx_result_t ltv_link_session_receive(
    ltv_link_session_t *session, const ltv_radio_event_t *event,
    uint64_t now_us)
{
    if (session == NULL || !session->initialized || event == NULL) {
        return LTV_LINK_SESSION_RX_INVALID_EVENT;
    }
    expire_before_receive(session, now_us);
    if (event->kind == LTV_EVENT_NONE) return LTV_LINK_SESSION_RX_NONE;
    if (event->kind == LTV_EVENT_ERROR) {
        session->authorization_armed = false;
        session->state = LTV_LINK_SESSION_ERROR;
        return LTV_LINK_SESSION_RX_RADIO_ERROR;
    }
    if (event->kind == LTV_EVENT_TIMEOUT) return LTV_LINK_SESSION_RX_NONE;
    if (event->kind == LTV_EVENT_RX_BAD_LENGTH) {
        return reject(session, LTV_LINK_SESSION_RX_REJECT_LENGTH);
    }
    if (event->kind != LTV_EVENT_RX) {
        return LTV_LINK_SESSION_RX_INVALID_EVENT;
    }
    if (!event->crc_ok) return reject(session, LTV_LINK_SESSION_RX_REJECT_CRC);
    if (event->length < LTV_LINK_HEADER_BYTES ||
        event->length > LTV_LINK_FRAME_MAX ||
        event->length > sizeof(event->bytes)) {
        return reject(session, LTV_LINK_SESSION_RX_REJECT_LENGTH);
    }

    ltv_link_packet_t packet = {0};
    const ltv_link_decode_result_t decoded =
        ltv_link_packet_decode(event->bytes, event->length, &packet);
    if (decoded == LTV_LINK_DECODE_LENGTH)
        return reject(session, LTV_LINK_SESSION_RX_REJECT_LENGTH);
    if (decoded == LTV_LINK_DECODE_VERSION)
        return reject(session, LTV_LINK_SESSION_RX_REJECT_VERSION);
    if (decoded == LTV_LINK_DECODE_TYPE)
        return reject(session, LTV_LINK_SESSION_RX_REJECT_TYPE);
    if (decoded != LTV_LINK_DECODE_OK)
        return reject(session, LTV_LINK_SESSION_RX_REJECT_FRAME);
    if (packet.sender_id != session->expected_peer_id)
        return reject(session, LTV_LINK_SESSION_RX_REJECT_PEER);
    if (packet.type != expected_rx_type(session))
        return reject(session, LTV_LINK_SESSION_RX_REJECT_TYPE);

    uint32_t nonce = 0u;
    ltv_link_data_payload_t data_payload = {0};
    if (session->exchange == LTV_LINK_SESSION_PING_PONG) {
        if (packet.sequence != SESSION_SEQUENCE)
            return reject(session, LTV_LINK_SESSION_RX_REJECT_SEQUENCE);
        if (!ltv_link_session_payload_decode(packet.type, packet.payload,
                                             packet.payload_len, &nonce)) {
            return reject(session, LTV_LINK_SESSION_RX_REJECT_NONCE);
        }
    } else if (session->role == LTV_LINK_SESSION_RESPONDER) {
        if (packet.payload_len <= LTV_LINK_DATA_DESTINATION_BYTES)
            return reject(session, LTV_LINK_SESSION_RX_REJECT_LENGTH);
        const uint16_t destination = ((uint16_t)packet.payload[0] << 8) |
                                     (uint16_t)packet.payload[1];
        if (destination == 0u || destination != session->local_id)
            return reject(session, LTV_LINK_SESSION_RX_REJECT_DESTINATION);
        if (!ltv_link_data_payload_decode(packet.payload, packet.payload_len,
                                         &data_payload)) {
            return reject(session, LTV_LINK_SESSION_RX_REJECT_LENGTH);
        }
    } else {
        uint16_t data_origin = 0u;
        if (!ltv_link_ack_payload_decode(packet.payload, packet.payload_len,
                                         &data_origin)) {
            return reject(session, LTV_LINK_SESSION_RX_REJECT_LENGTH);
        }
        if (data_origin != session->local_id)
            return reject(session, LTV_LINK_SESSION_RX_REJECT_MESSAGE_ID);
        if (packet.sequence != session->sequence)
            return reject(session, LTV_LINK_SESSION_RX_REJECT_SEQUENCE);
    }

    if (session->role == LTV_LINK_SESSION_RESPONDER) {
        if (session->state == LTV_LINK_SESSION_ARMED &&
            session->authorization_armed && session->tx_attempts == 0u) {
            session->nonce = nonce;
            session->sequence = packet.sequence;
            session->message_origin_id = packet.sender_id;
            session->message_destination_id = session->local_id;
            if (is_data_exchange(session->exchange)) {
                session->request_payload_len = packet.payload_len;
                memcpy(session->request_payload, packet.payload,
                       packet.payload_len);
            }
            if (session->exchange == LTV_LINK_SESSION_DATA_DURABLE_ACK) {
                session->deadline_us = deadline_after(
                    now_us, SESSION_STORAGE_TIMEOUT_US);
                session->state = LTV_LINK_SESSION_WAIT_STORAGE;
            } else {
                session->deadline_us = deadline_after(
                    now_us, LTV_LINK_SESSION_REPLY_DELAY_US);
                session->state = LTV_LINK_SESSION_RESPONSE_DELAY;
            }
            ++session->accepted_rx;
            return is_data_exchange(session->exchange) ?
                   LTV_LINK_SESSION_RX_DATA_ACCEPTED :
                   LTV_LINK_SESSION_RX_PING_ACCEPTED;
        }
        if (session->state == LTV_LINK_SESSION_RESPONSE_DELAY ||
            session->state == LTV_LINK_SESSION_WAIT_STORAGE ||
            session->state == LTV_LINK_SESSION_TX_ACTIVE ||
            session->state == LTV_LINK_SESSION_COMPLETE) {
            if (session->exchange == LTV_LINK_SESSION_PING_PONG &&
                packet.sequence == session->sequence && nonce == session->nonce) {
                ++session->duplicate_rx;
                return LTV_LINK_SESSION_RX_DUPLICATE;
            }
            if (is_data_exchange(session->exchange) &&
                packet.sequence == session->sequence &&
                packet.sender_id == session->message_origin_id) {
                if (same_request_payload(session, &packet)) {
                    ++session->duplicate_rx;
                    return LTV_LINK_SESSION_RX_DUPLICATE;
                }
                return reject(session, LTV_LINK_SESSION_RX_REJECT_MESSAGE_ID);
            }
        }
        return reject(session, LTV_LINK_SESSION_RX_REJECT_STATE);
    }

    const bool waiting_for_response =
        is_data_exchange(session->exchange) ?
        session->state == LTV_LINK_SESSION_WAIT_ACK :
        session->state == LTV_LINK_SESSION_WAIT_PONG;
    if (waiting_for_response) {
        if (session->exchange == LTV_LINK_SESSION_PING_PONG &&
            nonce != session->nonce) {
            return reject(session, LTV_LINK_SESSION_RX_REJECT_NONCE);
        }
        session->state = LTV_LINK_SESSION_COMPLETE;
        ++session->accepted_rx;
        if (!is_data_exchange(session->exchange))
            return LTV_LINK_SESSION_RX_PONG_ACCEPTED;
        return session->exchange == LTV_LINK_SESSION_DATA_DURABLE_ACK ?
               LTV_LINK_SESSION_RX_DURABLE_ACK_ACCEPTED :
               LTV_LINK_SESSION_RX_ACK_ACCEPTED;
    }
    if (session->state == LTV_LINK_SESSION_COMPLETE) {
        if (session->exchange == LTV_LINK_SESSION_PING_PONG &&
            packet.sequence == session->sequence && nonce == session->nonce) {
            ++session->duplicate_rx;
            return LTV_LINK_SESSION_RX_DUPLICATE;
        }
        if (is_data_exchange(session->exchange) &&
            packet.sequence == session->sequence) {
            ++session->duplicate_rx;
            return LTV_LINK_SESSION_RX_DUPLICATE;
        }
    }
    if (session->exchange == LTV_LINK_SESSION_PING_PONG &&
        session->nonce != 0u && nonce != session->nonce) {
        return reject(session, LTV_LINK_SESSION_RX_REJECT_NONCE);
    }
    return reject(session, LTV_LINK_SESSION_RX_REJECT_STATE);
}

bool ltv_link_session_storage_complete(ltv_link_session_t *session,
                                       bool persisted, uint64_t now_us)
{
    if (session == NULL || !session->initialized ||
        session->exchange != LTV_LINK_SESSION_DATA_DURABLE_ACK ||
        session->role != LTV_LINK_SESSION_RESPONDER ||
        session->state != LTV_LINK_SESSION_WAIT_STORAGE ||
        !session->authorization_armed || session->tx_attempts != 0u) {
        return false;
    }
    if (now_us >= session->deadline_us) {
        session->authorization_armed = false;
        session->state = LTV_LINK_SESSION_TIMEOUT;
        return false;
    }
    if (!persisted) {
        session->authorization_armed = false;
        session->state = LTV_LINK_SESSION_ERROR;
        return true;
    }
    session->deadline_us = deadline_after(now_us,
                                           LTV_LINK_SESSION_REPLY_DELAY_US);
    session->state = LTV_LINK_SESSION_RESPONSE_DELAY;
    return true;
}

ltv_link_session_action_t ltv_link_session_poll(
    ltv_link_session_t *session, uint64_t now_us, ltv_link_packet_t *reply)
{
    if (reply != NULL) memset(reply, 0, sizeof(*reply));
    if (session == NULL || !session->initialized) return LTV_LINK_SESSION_ACTION_NONE;
    expire_before_receive(session, now_us);
    if (session->state != LTV_LINK_SESSION_RESPONSE_DELAY ||
        now_us < session->deadline_us || reply == NULL) {
        return LTV_LINK_SESSION_ACTION_NONE;
    }
    if (!session->authorization_armed || session->tx_attempts != 0u ||
        (session->exchange == LTV_LINK_SESSION_PING_PONG && session->nonce == 0u)) {
        session->authorization_armed = false;
        session->state = LTV_LINK_SESSION_ERROR;
        return LTV_LINK_SESSION_ACTION_NONE;
    }

    const bool data_ack = is_data_exchange(session->exchange);
    const bool durable_ack =
        session->exchange == LTV_LINK_SESSION_DATA_DURABLE_ACK;
    *reply = (ltv_link_packet_t){
        .type = durable_ack ? LTV_LINK_TYPE_ACK_DURABLE :
                data_ack ? LTV_LINK_TYPE_ACK : LTV_LINK_TYPE_PONG,
        .sender_id = session->local_id,
        .sequence = session->sequence,
        .payload_len = data_ack ? LTV_LINK_ACK_PAYLOAD_BYTES :
                                  LTV_LINK_SESSION_PAYLOAD_BYTES
    };
    const bool payload_ok = data_ack ?
        ltv_link_ack_payload_encode(session->message_origin_id, reply->payload) :
        ltv_link_session_payload_encode(reply->type, session->nonce,
                                        reply->payload);
    if (!payload_ok) {
        memset(reply, 0, sizeof(*reply));
        session->authorization_armed = false;
        session->state = LTV_LINK_SESSION_ERROR;
        return LTV_LINK_SESSION_ACTION_NONE;
    }
    session->authorization_armed = false; /* consumed before physical staging */
    ++session->tx_attempts;
    session->state = LTV_LINK_SESSION_TX_ACTIVE;
    if (durable_ack) return LTV_LINK_SESSION_ACTION_SEND_DURABLE_ACK;
    return data_ack ? LTV_LINK_SESSION_ACTION_SEND_ACK :
                      LTV_LINK_SESSION_ACTION_SEND_PONG;
}

bool ltv_link_session_tx_done(ltv_link_session_t *session, uint64_t now_us)
{
    if (session == NULL || !session->initialized ||
        session->state != LTV_LINK_SESSION_TX_ACTIVE ||
        session->tx_attempts != 1u) return false;
    if (session->role == LTV_LINK_SESSION_INITIATOR) {
        session->deadline_us = deadline_after(
            now_us, is_data_exchange(session->exchange) ?
                    LTV_LINK_SESSION_ACK_TIMEOUT_US :
                    LTV_LINK_SESSION_PONG_TIMEOUT_US);
        session->state = is_data_exchange(session->exchange) ?
                         LTV_LINK_SESSION_WAIT_ACK :
                         LTV_LINK_SESSION_WAIT_PONG;
    } else {
        session->state = LTV_LINK_SESSION_COMPLETE;
    }
    return true;
}

bool ltv_link_session_tx_failed(ltv_link_session_t *session, bool timed_out)
{
    if (session == NULL || !session->initialized ||
        session->state != LTV_LINK_SESSION_TX_ACTIVE ||
        session->tx_attempts != 1u) return false;
    session->authorization_armed = false;
    session->state = timed_out ? LTV_LINK_SESSION_TIMEOUT : LTV_LINK_SESSION_ERROR;
    return true;
}

bool ltv_link_session_abort(ltv_link_session_t *session)
{
    if (session == NULL || !session->initialized) return false;
    if (!ltv_link_session_is_terminal(session)) {
        session->authorization_armed = false;
        session->state = LTV_LINK_SESSION_ABORTED;
    }
    return true;
}
