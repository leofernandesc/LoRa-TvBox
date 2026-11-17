#include "bench_rf_gate.h"

ltv_bench_rf_gate_result_t ltv_bench_rf_gate_evaluate(
    const ltv_bench_rf_evidence_t *e,
    int32_t *upper_eirp_tenth_dbm)
{
    if (upper_eirp_tenth_dbm != 0) *upper_eirp_tenth_dbm = 0;
    if (e == 0 || upper_eirp_tenth_dbm == 0) return LTV_RF_GATE_BLOCKED_INPUTS;
    if (!e->authorization_documented || !e->regulatory_basis_reviewed ||
        !e->antenna_gain_documented || !e->conducted_power_measured ||
        !e->out_of_band_checked || !e->supply_validated ||
        !e->test_setup_approved) return LTV_RF_GATE_BLOCKED_EVIDENCE;

    /* Plausibility guard against overflow, swapped units and blanks.
     * These are NOT legal limits; they guard data entry only. */
    if (e->conducted_power_tenth_dbm < -100 ||
        e->conducted_power_tenth_dbm > 200 ||
        e->antenna_gain_tenth_dbi < -100 ||
        e->antenna_gain_tenth_dbi > 200 ||
        e->feed_loss_tenth_db > 200 ||
        e->measurement_uncertainty_tenth_db < LTV_BENCH_RF_MIN_MARGIN_TENTH_DB ||
        e->measurement_uncertainty_tenth_db > 200) {
        return LTV_RF_GATE_BLOCKED_INPUTS;
    }
    const int32_t upper = (int32_t)e->conducted_power_tenth_dbm +
                          (int32_t)e->antenna_gain_tenth_dbi -
                          (int32_t)e->feed_loss_tenth_db +
                          (int32_t)e->measurement_uncertainty_tenth_db;
    *upper_eirp_tenth_dbm = upper;
    if (upper > LTV_BENCH_RF_MAX_EIRP_TENTH_DBM) {
        return LTV_RF_GATE_BLOCKED_EIRP;
    }
    return LTV_RF_GATE_READY_FOR_HUMAN_REVIEW;
}
