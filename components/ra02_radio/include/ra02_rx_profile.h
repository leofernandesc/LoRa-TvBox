#ifndef RA02_RX_PROFILE_H
#define RA02_RX_PROFILE_H

#include <stdbool.h>
#include <stdint.h>

#define RA02_BENCH_CENTER_HZ          (433920000u)
#define RA02_BENCH_BANDWIDTH_HZ       (125000u)
#define RA02_BENCH_MIN_HZ            (433000000u)
#define RA02_BENCH_MAX_HZ            (435000000u)
#define RA02_BENCH_MAX_PAYLOAD       (64u)

/* SX1278, 32 MHz XTAL. LoRa: BW125, SF7, CR4/5, explicit header, CRC.
 * This RX-only profile is provisional; TX remains unavailable.
 */
typedef struct {
    uint32_t center_hz;
    uint8_t frf[3];
    uint8_t modem_config_1;
    uint8_t modem_config_2;
    uint8_t modem_config_3;
    uint8_t preamble_msb;
    uint8_t preamble_lsb;
    uint8_t sync_word;
    uint8_t max_payload;
} ra02_rx_profile_t;

/* Reject center frequencies whose 125 kHz nominal channel would extend
 * outside the 433-435 MHz planning band. This does NOT certify compliance.
 */
bool ra02_rx_profile_make(uint32_t center_hz, ra02_rx_profile_t *profile);

/* Only the explicitly used RX modem registers may be written by this stage. */
bool ra02_rx_profile_register_allowed(uint8_t reg);

#endif
