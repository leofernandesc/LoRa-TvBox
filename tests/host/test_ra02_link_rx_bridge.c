#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "link_rx.h"
#include "ra02_rx_adapter.h"

static size_t ping(uint16_t sender, uint32_t sequence, uint8_t *buffer)
{
    const ltv_link_packet_t packet = {
        .type = LTV_LINK_TYPE_PING, .sender_id = sender,
        .sequence = sequence, .payload_len = 4u,
        .payload = {'P', 'I', 'N', 'G'}
    };
    size_t length = 0u;
    assert(ltv_link_packet_encode(&packet, buffer, LTV_LINK_FRAME_MAX, &length));
    assert(length == 15u);
    return length;
}

static ltv_link_rx_result_t ingest(ltv_link_rx_t *rx, ra02_rx_kind_t kind,
                                    const uint8_t *buffer, size_t length,
                                    ltv_link_rx_outcome_t *out)
{
    ltv_radio_event_t e = {0};
    assert(ra02_rx_translate(kind, buffer, length, -396, 24, &e));
    assert(!e.simulated); /* Hardware mapping never marks an event as simulated. */
    assert(ltv_link_rx_ingest(rx, &e, out));
    return out->result;
}

int main(void)
{
    ltv_link_rx_t rx = {0};
    ltv_link_rx_outcome_t out = {0};
    uint8_t frame[RA02_RX_FRAME_MAX] = {0};
    uint8_t other[RA02_RX_FRAME_MAX] = {0};
    ltv_radio_event_t event = {0};
    assert(!ltv_link_rx_init(NULL, 2u));
    assert(!ltv_link_rx_init(&rx, 0u));
    assert(ltv_link_rx_init(&rx, 2u));
    assert(!ltv_link_rx_ingest(&rx, NULL, &out));
    assert(!ltv_link_rx_ingest(&rx, &event, NULL));

    assert(ingest(&rx, RA02_RX_NO_EVENT, NULL, 0u, &out) == LTV_RX_NONE);
    assert(ingest(&rx, RA02_RX_TIMEOUT, NULL, 0u, &out) == LTV_RX_TIMEOUT);
    assert(ingest(&rx, RA02_RX_CRC_ERROR, NULL, 0u, &out) == LTV_RX_CRC_ERROR);
    assert(ingest(&rx, RA02_RX_BAD_LENGTH, NULL, 0u, &out) == LTV_RX_BAD_LENGTH);
    assert(rx.timeouts == 1u && rx.crc_errors == 1u && rx.bad_lengths == 1u);
    assert(!ra02_rx_translate(RA02_RX_FRAME, NULL, 15u, 0, 0, &event));
    assert(!ra02_rx_translate(RA02_RX_FRAME, frame, 0u, 0, 0, &event));
    assert(!ra02_rx_translate(RA02_RX_FRAME, frame, RA02_RX_FRAME_MAX + 1u,
                              0, 0, &event));
    assert(!ra02_rx_translate((ra02_rx_kind_t)255, frame, 1u, 0, 0, &event));
    assert(!ra02_rx_translate(RA02_RX_FRAME, frame, 15u, 0, 0, NULL));

    size_t length = ping(2u, 1u, frame);
    assert(ingest(&rx, RA02_RX_FRAME, frame, length, &out) == LTV_RX_ACCEPTED);
    assert(out.packet.sender_id == 2u && out.packet.sequence == 1u);
    assert(out.length == 15u && out.rssi_q4 == -396 && out.snr_q4 == 24);
    assert(ingest(&rx, RA02_RX_FRAME, frame, length, &out) == LTV_RX_DUPLICATE_OR_OLD);
    length = ping(2u, 3u, frame);
    assert(ingest(&rx, RA02_RX_FRAME, frame, length, &out) == LTV_RX_ACCEPTED);
    length = ping(2u, 2u, frame);
    assert(ingest(&rx, RA02_RX_FRAME, frame, length, &out) == LTV_RX_DUPLICATE_OR_OLD);
    assert(rx.tracker.accepted == 2u && rx.tracker.duplicate_or_old == 2u);
    assert(rx.tracker.skipped_sequences == 1u);

    length = ping(1u, 4u, other);
    assert(ingest(&rx, RA02_RX_FRAME, other, length, &out) == LTV_RX_UNEXPECTED_PEER);
    assert(rx.unexpected_peer == 1u && rx.tracker.accepted == 2u);
    length = ping(2u, 4u, frame);
    frame[2] = 99u;
    assert(ingest(&rx, RA02_RX_FRAME, frame, length, &out) == LTV_RX_MALFORMED);
    assert(out.decode_error == LTV_LINK_DECODE_VERSION);
    frame[2] = LTV_LINK_VERSION;
    assert(ingest(&rx, RA02_RX_FRAME, frame, 10u, &out) == LTV_RX_MALFORMED);
    assert(out.decode_error == LTV_LINK_DECODE_LENGTH);
    assert(ingest(&rx, RA02_RX_FRAME, frame, 44u, &out) == LTV_RX_MALFORMED);
    assert(out.decode_error == LTV_LINK_DECODE_LENGTH);
    assert(ingest(&rx, RA02_RX_FRAME, frame, 64u, &out) == LTV_RX_MALFORMED);
    assert(out.decode_error == LTV_LINK_DECODE_LENGTH);
    assert(rx.malformed == 4u && rx.tracker.accepted == 2u);
    assert(ingest(&rx, RA02_RX_FRAME, frame, length, &out) == LTV_RX_ACCEPTED);
    assert(rx.tracker.accepted == 3u);

    /* Event types forbidden in RX-only firmware are not misclassified. */
    event = (ltv_radio_event_t){.kind = LTV_EVENT_DONE};
    assert(ltv_link_rx_ingest(&rx, &event, &out));
    assert(out.result == LTV_RX_INVALID_EVENT && rx.invalid_events == 1u);
    event.kind = LTV_EVENT_ERROR;
    assert(ltv_link_rx_ingest(&rx, &event, &out));
    assert(out.result == LTV_RX_RADIO_ERROR && rx.radio_errors == 1u);

    /* The generic ingress can also consume synthetic RX events, explicitly tagged. */
    event = (ltv_radio_event_t){.kind=LTV_EVENT_RX, .crc_ok=true,
                                .simulated=true, .length=length};
    memcpy(event.bytes, frame, length);
    assert(ltv_link_rx_ingest(&rx, &event, &out));
    assert(out.simulated && out.result == LTV_RX_DUPLICATE_OR_OLD);
    printf("PASS: 2B.2F physical RX adapter/ingress, limits, diagnostics and peer tracking (host only)\n");
    return 0;
}
