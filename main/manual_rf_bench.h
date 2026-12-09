#pragma once
#include "dtn_session_fsm.h"

bool ltv_bench_install_tx_gate(ltv_radio_hal_t *radio);
void ltv_bench_run(ltv_dtn_node_t *node, ltv_bundle_store_t *store);
