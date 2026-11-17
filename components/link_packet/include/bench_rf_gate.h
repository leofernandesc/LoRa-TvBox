#ifndef LTV_BENCH_RF_GATE_H
#define LTV_BENCH_RF_GATE_H

#include <stdbool.h>
#include <stdint.h>

/* Conservative preflight calculation, not a regulatory certification.
 * Values are signed/unsigned tenths of a dB. Do not assert approval when
 * measurement or legal documentation is absent. This module has NO RF API.
 */
#define LTV_BENCH_RF_MAX_EIRP_TENTH_DBM 100
#define LTV_BENCH_RF_MIN_MARGIN_TENTH_DB 10

typedef struct {
    bool authorization_documented;
    bool regulatory_basis_reviewed;
    bool antenna_gain_documented;
    bool conducted_power_measured;
    bool out_of_band_checked;
    bool supply_validated;
    bool test_setup_approved;
    int16_t conducted_power_tenth_dbm;
    int16_t antenna_gain_tenth_dbi;
    uint16_t feed_loss_tenth_db;
    uint16_t measurement_uncertainty_tenth_db;
} ltv_bench_rf_evidence_t;

typedef enum {
    LTV_RF_GATE_BLOCKED_EVIDENCE = 0,
    LTV_RF_GATE_BLOCKED_INPUTS,
    LTV_RF_GATE_BLOCKED_EIRP,
    LTV_RF_GATE_READY_FOR_HUMAN_REVIEW
} ltv_bench_rf_gate_result_t;

/* Calculate upper-bound EIRP in 0.1 dBm, including measurement uncertainty.
 * The readiness result is informational: it does not enable any radio TX.
 */
ltv_bench_rf_gate_result_t ltv_bench_rf_gate_evaluate(
    const ltv_bench_rf_evidence_t *evidence,
    int32_t *upper_eirp_tenth_dbm);

#endif
