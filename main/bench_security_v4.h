#pragma once
#include "dtn_fsm_v4.h"
#include "esp_err.h"

#define LTV_BENCH_KEY_PARTITION "ltv_keys"
#define LTV_BENCH_KEY_NAMESPACE "ltv_auth"

/* Isolated ESP32-S3 bench only. Zero initialize, single task owner.
 * Never log/copy the context. Unencrypted NVS is NOT production protection. */
typedef struct {
    uint16_t local_id,peer_id;
    uint8_t root[32],last_nonce[16];
    bool ready,nonce_seen;
} ltv_bench_security_t;

/* Call only when this application exclusively owns SAR ADC/RNG entropy,
 * Wi-Fi/Bluetooth are disabled and no other ADC user exists. The explicit
 * flag is a caller contract, not detection of other running peripherals.
 * No NVS erase or default key on errors. */
esp_err_t ltv_bench_security_load(ltv_bench_security_t *s,uint16_t local_id,
                                 uint16_t peer_id,bool exclusive_entropy);
void ltv_bench_security_clear(ltv_bench_security_t *s);
bool ltv_bench_security_key(void *ctx,uint16_t peer,uint8_t key[32]);
bool ltv_bench_security_entropy(void *ctx,uint8_t *out,size_t len);
