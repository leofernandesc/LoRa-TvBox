#ifndef LTV_MOCK_AIR_H
#define LTV_MOCK_AIR_H

#include "lora_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LTV_MOCK_AIR_MAX_NODES 16u
#define LTV_MOCK_AIR_QUEUE_DEPTH 64u

typedef struct {
    uint32_t src_index;
    ltv_lora_modulation_t mod;
    uint64_t start_us;
    uint64_t end_us;
    uint8_t len;
    uint8_t data[LTV_LORA_MAX_PAYLOAD_BYTES];
} ltv_mock_air_frame_t;

typedef struct {
    uint64_t clock_us;
    size_t node_count;
    /* Pairwise link matrix: rssi_dbm[src][dst], snr_db[src][dst], loss_permille[src][dst] */
    int16_t link_rssi_dbm[LTV_MOCK_AIR_MAX_NODES][LTV_MOCK_AIR_MAX_NODES];
    int8_t link_snr_db[LTV_MOCK_AIR_MAX_NODES][LTV_MOCK_AIR_MAX_NODES];
    uint16_t loss_permille[LTV_MOCK_AIR_MAX_NODES][LTV_MOCK_AIR_MAX_NODES];
    uint32_t prng_state;

    ltv_mock_air_frame_t in_air[LTV_MOCK_AIR_QUEUE_DEPTH];
    size_t in_air_count;

    uint32_t total_transmissions;
    uint32_t total_collisions;
    uint32_t total_cad_busy;
} ltv_mock_air_medium_t;

typedef struct {
    ltv_mock_air_medium_t *medium;
    uint32_t node_index;
    bool initialized;
    bool rx_active;
    bool sleeping;

    ltv_mock_air_frame_t rx_fifo[LTV_MOCK_AIR_QUEUE_DEPTH];
    size_t rx_head;
    size_t rx_count;
} ltv_mock_radio_node_t;

void ltv_mock_air_init(ltv_mock_air_medium_t *medium, uint32_t seed);
void ltv_mock_air_set_link(ltv_mock_air_medium_t *medium, uint32_t a, uint32_t b,
                           int16_t rssi_dbm, int8_t snr_db, uint16_t loss_permille);
void ltv_mock_air_advance_us(ltv_mock_air_medium_t *medium, uint64_t delta_us);

ltv_radio_status_t ltv_mock_radio_bind(ltv_radio_hal_t *hal, ltv_mock_radio_node_t *node,
                                       ltv_mock_air_medium_t *medium,
                                       const ltv_board_config_t *board);

#ifdef __cplusplus
}
#endif

#endif /* LTV_MOCK_AIR_H */
