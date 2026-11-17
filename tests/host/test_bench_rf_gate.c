#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "bench_rf_gate.h"

int main(void)
{
    int32_t upper = 999;
    ltv_bench_rf_evidence_t e = {0};
    assert(ltv_bench_rf_gate_evaluate(&e, &upper) == LTV_RF_GATE_BLOCKED_EVIDENCE);
    assert(upper == 0);
    assert(ltv_bench_rf_gate_evaluate(NULL, &upper) == LTV_RF_GATE_BLOCKED_INPUTS);
    assert(ltv_bench_rf_gate_evaluate(&e, NULL) == LTV_RF_GATE_BLOCKED_INPUTS);
    assert(ltv_bench_rf_gate_evaluate(NULL, NULL) == LTV_RF_GATE_BLOCKED_INPUTS);

    e.authorization_documented = true;
    e.regulatory_basis_reviewed = true;
    e.antenna_gain_documented = true;
    e.conducted_power_measured = true;
    e.out_of_band_checked = true;
    e.supply_validated = true;
    e.test_setup_approved = true;
    e.conducted_power_tenth_dbm = 70; /* synthetic example, NOT measured */
    e.antenna_gain_tenth_dbi = 20;
    e.feed_loss_tenth_db = 10;
    e.measurement_uncertainty_tenth_db = 20;
    assert(ltv_bench_rf_gate_evaluate(&e, &upper) == LTV_RF_GATE_READY_FOR_HUMAN_REVIEW);
    assert(upper == 100);
    e.conducted_power_tenth_dbm = 71;
    assert(ltv_bench_rf_gate_evaluate(&e, &upper) == LTV_RF_GATE_BLOCKED_EIRP);
    assert(upper == 101);
    e.conducted_power_tenth_dbm = 70;
    e.out_of_band_checked = false;
    assert(ltv_bench_rf_gate_evaluate(&e, &upper) == LTV_RF_GATE_BLOCKED_EVIDENCE);
    assert(upper == 0);
    e.out_of_band_checked = true;
    e.measurement_uncertainty_tenth_db = 0;
    assert(ltv_bench_rf_gate_evaluate(&e, &upper) == LTV_RF_GATE_BLOCKED_INPUTS);
    e.measurement_uncertainty_tenth_db = 20;
    e.feed_loss_tenth_db = 201;
    assert(ltv_bench_rf_gate_evaluate(&e, &upper) == LTV_RF_GATE_BLOCKED_INPUTS);
    puts("PASS: fail-closed RF preflight evidence, EIRP bound and unit guards (offline)");
    return 0;
}
