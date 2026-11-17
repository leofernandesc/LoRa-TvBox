#include "ra02_rx_profile.h"

#include <stddef.h>

bool ra02_rx_profile_make(uint32_t center_hz, ra02_rx_profile_t *profile)
{
    if (profile == NULL) {
        return false;
    }
    const uint32_t half_bw = RA02_BENCH_BANDWIDTH_HZ / 2u;
    if (center_hz < RA02_BENCH_MIN_HZ + half_bw ||
        center_hz > RA02_BENCH_MAX_HZ - half_bw) {
        return false;
    }

    /* FRF = round(center_hz * 2^19 / 32 MHz). Use 64-bit arithmetic. */
    const uint64_t frf = ((uint64_t)center_hz * (1ull << 19) + 16000000ull) /
                         32000000ull;
    if (frf > 0xffffffull) {
        return false;
    }

    *profile = (ra02_rx_profile_t) {
        .center_hz = center_hz,
        .frf = {
            (uint8_t)(frf >> 16),
            (uint8_t)(frf >> 8),
            (uint8_t)frf
        },
        .modem_config_1 = 0x72u, /* BW125, coding 4/5, explicit header */
        .modem_config_2 = 0x74u, /* SF7, CRC on */
        .modem_config_3 = 0x04u, /* AGC on; no low-rate optimization */
        .preamble_msb = 0x00u,
        .preamble_lsb = 0x08u,
        .sync_word = 0x12u,      /* public LoRa sync word, not authentication */
        .max_payload = RA02_BENCH_MAX_PAYLOAD
    };
    return true;
}

bool ra02_rx_profile_register_allowed(uint8_t reg)
{
    switch (reg) {
    case 0x06u: /* RegFrfMsb */
    case 0x07u: /* RegFrfMid */
    case 0x08u: /* RegFrfLsb */
    case 0x0fu: /* RegFifoRxBaseAddr */
    case 0x1du: /* RegModemConfig1 */
    case 0x1eu: /* RegModemConfig2 */
    case 0x20u: /* RegPreambleMsb */
    case 0x21u: /* RegPreambleLsb */
    case 0x23u: /* RegMaxPayloadLength */
    case 0x26u: /* RegModemConfig3 */
    case 0x39u: /* RegSyncWord */
    case 0x40u: /* RegDioMapping1, DIO0 = RxDone */
        return true;
    default:
        return false;
    }
}
