#include "link_session.h"

#include <limits.h>
#include <string.h>

#include "link_packet.h"

#define SESSION_SEQUENCE 1u

static uint64_t deadline_after(uint64_t now_us, uint64_t interval_us)
{
    return UINT64_MAX - now_us < interval_us ? UINT64_MAX : now_us + interval_us;
}

bool ltv_link_session_is_terminal(const ltv_link_session_t *session)
{
    if (session == NULL || !session->initialized) return true;
    return session->state == LTV_LINK_SESSION_COMPLETE ||
           session->state == LTV_LINK_SESSION_TIMEOUT ||
           session->state == LTV_LINK_SESSION_ABORTED ||
           session->state == LTV_LINK_SESSION_ERROR;
}

bool ltv_link_session_init(ltv_link_session_t *session,
                           ltv_link_session_role_t role,
                           uint16_t local_id, uint16_t expected_peer_id)
{
    if (session == NULL ||
        (role != LTV_LINK_SESSION_INITIATOR &&
         role != LTV_LINK_SESSION_RESPONDER) ||
        local_id == 0u || expected_peer_id == 0u ||
        local_id == expected_peer_id) return false;
    *session = (ltv_link_session_t){
        .role = role,
        .state = LTV_LINK_SESSION_IDLE,
        .local_id = local_id,
        .expected_peer_id = expected_peer_id,
        .initialized = true
    };
    return true;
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
    session->tx_attempts = 1u;
    session->state = LTV_LINK_SESSION_TX_ACTIVE;
    return true;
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
    case LTV_LINK_SESSION_RX_REJECT_STATE: ++session->rejected_state; break;
    default: break;
    }
    return result;
}

static void expire_before_receive(ltv_link_session_t *session, uint64_t now_us)
{
    if ((session->state == LTV_LINK_SESSION_ARMED ||
         session->state == LTV_LINK_SESSION_WAIT_PONG) &&
        now_us >= session->deadline_us) {
        session->authorization_armed = false;
        session->state = LTV_LINK_SESSION_TIMEOUT;
    }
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
    if (packet.sequence != SESSION_SEQUENCE)
        return reject(session, LTV_LINK_SESSION_RX_REJECT_SEQUENCE);

    const uint8_t expected_type = session->role == LTV_LINK_SESSION_RESPONDER ?
                                  LTV_LINK_TYPE_PING : LTV_LINK_TYPE_PONG;
    if (packet.type != expected_type)
        return reject(session, LTV_LINK_SESSION_RX_REJECT_TYPE);
    uint32_t nonce = 0u;
    if (!ltv_link_session_payload_decode(packet.type, packet.payload,
                                         packet.payload_len, &nonce)) {
        return reject(session, LTV_LINK_SESSION_RX_REJECT_NONCE);
    }

    if (session->role == LTV_LINK_SESSION_RESPONDER) {
        if (session->state == LTV_LINK_SESSION_ARMED &&
            session->authorization_armed && session->tx_attempts == 0u) {
            session->nonce = nonce;
            session->deadline_us = deadline_after(
                now_us, LTV_LINK_SESSION_REPLY_DELAY_US);
            session->state = LTV_LINK_SESSION_RESPONSE_DELAY;
            ++session->accepted_rx;
            return LTV_LINK_SESSION_RX_PING_ACCEPTED;
        }
        if ((session->state == LTV_LINK_SESSION_RESPONSE_DELAY ||
             session->state == LTV_LINK_SESSION_TX_ACTIVE ||
             session->state == LTV_LINK_SESSION_COMPLETE) &&
            nonce == session->nonce) {
            ++session->duplicate_rx;
            return LTV_LINK_SESSION_RX_DUPLICATE;
        }
        return reject(session, LTV_LINK_SESSION_RX_REJECT_STATE);
    }

    if (session->state == LTV_LINK_SESSION_WAIT_PONG) {
        if (nonce != session->nonce)
            return reject(session, LTV_LINK_SESSION_RX_REJECT_NONCE);
        session->state = LTV_LINK_SESSION_COMPLETE;
        ++session->accepted_rx;
        return LTV_LINK_SESSION_RX_PONG_ACCEPTED;
    }
    if (session->state == LTV_LINK_SESSION_COMPLETE && nonce == session->nonce) {
        ++session->duplicate_rx;
        return LTV_LINK_SESSION_RX_DUPLICATE;
    }
    if (session->nonce != 0u && nonce != session->nonce)
        return reject(session, LTV_LINK_SESSION_RX_REJECT_NONCE);
    return reject(session, LTV_LINK_SESSION_RX_REJECT_STATE);
}

ltv_link_session_action_t ltv_link_session_poll(
    ltv_link_session_t *session, uint64_t now_us, ltv_link_packet_t *pong)
{
    if (pong != NULL) memset(pong, 0, sizeof(*pong));
    if (session == NULL || !session->initialized) return LTV_LINK_SESSION_ACTION_NONE;
    expire_before_receive(session, now_us);
    if (session->state != LTV_LINK_SESSION_RESPONSE_DELAY ||
        now_us < session->deadline_us || pong == NULL) {
        return LTV_LINK_SESSION_ACTION_NONE;
    }
    if (!session->authorization_armed || session->tx_attempts != 0u ||
        session->nonce == 0u) {
        session->authorization_armed = false;
        session->state = LTV_LINK_SESSION_ERROR;
        return LTV_LINK_SESSION_ACTION_NONE;
    }
    *pong = (ltv_link_packet_t){
        .type = LTV_LINK_TYPE_PONG,
        .sender_id = session->local_id,
        .sequence = SESSION_SEQUENCE,
        .payload_len = LTV_LINK_SESSION_PAYLOAD_BYTES
    };
    if (!ltv_link_session_payload_encode(pong->type, session->nonce,
                                         pong->payload)) {
        memset(pong, 0, sizeof(*pong));
        session->authorization_armed = false;
        session->state = LTV_LINK_SESSION_ERROR;
        return LTV_LINK_SESSION_ACTION_NONE;
    }
    session->authorization_armed = false; /* consumed before physical staging */
    ++session->tx_attempts;
    session->state = LTV_LINK_SESSION_TX_ACTIVE;
    return LTV_LINK_SESSION_ACTION_SEND_PONG;
}

bool ltv_link_session_tx_done(ltv_link_session_t *session, uint64_t now_us)
{
    if (session == NULL || !session->initialized ||
        session->state != LTV_LINK_SESSION_TX_ACTIVE ||
        session->tx_attempts != 1u) return false;
    if (session->role == LTV_LINK_SESSION_INITIATOR) {
        session->deadline_us = deadline_after(
            now_us, LTV_LINK_SESSION_PONG_TIMEOUT_US);
        session->state = LTV_LINK_SESSION_WAIT_PONG;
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
