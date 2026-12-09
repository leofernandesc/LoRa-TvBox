#pragma once
#include "dtn_fsm_v4.h"
bool ltv_auth_bench_install_gate(ltv_radio_hal_t *r);
void ltv_auth_bench_run(ltv_radio_hal_t *r,ltv_bundle_store_t *store,
                        uint16_t id,const ltv_lora_modulation_t *profile);
