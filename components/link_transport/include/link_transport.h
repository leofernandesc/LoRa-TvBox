#ifndef LTV_LINK_TRANSPORT_H
#define LTV_LINK_TRANSPORT_H
#include "bench_tx_fsm.h"
#include "link_packet.h"

/* Commands, asynchronous events and operation results are separate. No registers. */
typedef enum { LTV_RADIO_OK, LTV_RADIO_UNSUPPORTED, LTV_RADIO_INVALID,
               LTV_RADIO_BUSY, LTV_RADIO_IO } ltv_radio_result_t;
typedef enum { LTV_RADIO_INIT, LTV_RADIO_PREPARE, LTV_RADIO_SEND,
               LTV_RADIO_SAFE } ltv_radio_command_t;
typedef enum { LTV_EVENT_NONE, LTV_EVENT_DONE, LTV_EVENT_RX,
               LTV_EVENT_TIMEOUT, LTV_EVENT_ERROR,
               LTV_EVENT_RX_BAD_LENGTH } ltv_radio_event_kind_t;
typedef struct {
    ltv_radio_event_kind_t kind;
    size_t length;
    uint8_t bytes[LTV_LINK_FRAME_MAX];
    bool crc_ok;
    bool simulated;
    int16_t rssi_q4, snr_q4;
} ltv_radio_event_t;
typedef struct {
    void *context;
    bool host_simulation;
    ltv_radio_result_t (*command)(void *, ltv_radio_command_t, const uint8_t *, size_t);
} ltv_radio_port_t;
/* Fail-closed production policy. Not a replacement for the existing RX driver. */
ltv_radio_result_t ltv_radio_tx_unavailable(void *, ltv_radio_command_t,
                                           const uint8_t *, size_t);

#ifdef LTV_BENCH_HOST_TX_SIM_ONLY
/* Never compiled into ESP-IDF: inherited header rejects ESP_PLATFORM + SIM. */
typedef struct {
    bool initialized, prepared, pending;
    bool fail_init, fail_send, fail_safe;
    size_t length;
    uint8_t bytes[LTV_LINK_FRAME_MAX];
    uint32_t sent;
} ltv_sim_radio_t;
ltv_radio_port_t ltv_sim_radio_port(ltv_sim_radio_t *radio);
/* Test channel owns delivery/drop/duplication. Completion copies a bounded event. */
ltv_radio_result_t ltv_sim_radio_complete(ltv_sim_radio_t *, ltv_radio_event_t *);

typedef struct {
    ltv_bench_tx_fsm_t tx;
    ltv_radio_port_t port;
    ltv_link_tracker_t rx;
    uint32_t delivered, crc_errors, malformed, unexpected_peer;
    uint32_t timeouts, aborts, backend_errors, invalid_events;
    bool initialized;
} ltv_sim_link_t;
bool ltv_sim_link_init(ltv_sim_link_t *, ltv_radio_port_t,
                        const ltv_bench_tx_plan_t *, uint16_t peer);
bool ltv_sim_link_begin(ltv_sim_link_t *, uint32_t now);
ltv_radio_result_t ltv_sim_link_step(ltv_sim_link_t *, uint32_t now);
bool ltv_sim_link_event(ltv_sim_link_t *, const ltv_radio_event_t *, uint32_t now);
ltv_radio_result_t ltv_sim_link_abort(ltv_sim_link_t *);
#endif
#endif
