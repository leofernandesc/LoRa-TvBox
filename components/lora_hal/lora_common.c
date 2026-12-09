#include "lora_hal.h"
#include <string.h>

void ltv_lora_make_board_config(ltv_board_preset_t preset, ltv_board_config_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->preset = preset;
    out->pins.busy_gpio = -1;
    out->pins.vext_gpio = -1;
    out->pins.fem_csd_gpio = -1;
    out->pins.fem_cps_gpio = -1;

    switch (preset) {
    case LTV_BOARD_PRESET_HELTEC_V4:
        /* Primary target: Heltec WiFi LoRa 32 V4 (ESP32-S3 + SX1262 + Front-End PA) */
        out->chip = LTV_CHIP_SX1262;
        out->band = LTV_BAND_915_928;
        out->pins.nss_gpio = 8;
        out->pins.sck_gpio = 9;
        out->pins.mosi_gpio = 10;
        out->pins.miso_gpio = 11;
        out->pins.rst_gpio = 12;
        out->pins.busy_gpio = 13;
        out->pins.dio_irq_gpio = 14;
        out->pins.vext_gpio = 36;
        out->pins.fem_csd_gpio = 2;
        out->pins.fem_cps_gpio = 46;
        out->spi_clock_hz = 8000000u;
        out->has_tcxo_dio3 = true;
        out->tcxo_Mv = 1800u;
        out->dio2_rf_switch = true;
        out->max_tx_power_dbm = 22;
        break;

    case LTV_BOARD_PRESET_HELTEC_V3:
        /* Heltec WiFi LoRa 32 V3 (ESP32-S3 + SX1262, no external FEM) */
        out->chip = LTV_CHIP_SX1262;
        out->band = LTV_BAND_915_928;
        out->pins.nss_gpio = 8;
        out->pins.sck_gpio = 9;
        out->pins.mosi_gpio = 10;
        out->pins.miso_gpio = 11;
        out->pins.rst_gpio = 12;
        out->pins.busy_gpio = 13;
        out->pins.dio_irq_gpio = 14;
        out->pins.vext_gpio = 36;
        out->spi_clock_hz = 8000000u;
        out->has_tcxo_dio3 = true;
        out->tcxo_Mv = 1800u;
        out->dio2_rf_switch = true;
        out->max_tx_power_dbm = 22;
        break;

    case LTV_BOARD_PRESET_HELTEC_V2:
        /* Heltec WiFi LoRa 32 V2 / ESP32 + SX1276 (915 MHz) */
        out->chip = LTV_CHIP_SX1276;
        out->band = LTV_BAND_915_928;
        out->pins.nss_gpio = 18;
        out->pins.sck_gpio = 5;
        out->pins.mosi_gpio = 27;
        out->pins.miso_gpio = 19;
        out->pins.rst_gpio = 14;
        out->pins.dio_irq_gpio = 26;
        out->pins.vext_gpio = 21;
        out->spi_clock_hz = 4000000u;
        out->has_tcxo_dio3 = false;
        out->dio2_rf_switch = false;
        out->max_tx_power_dbm = 20;
        break;

    case LTV_BOARD_PRESET_ESP32_RA02_433:
        /* Bench profile: ESP32 + Ai-Thinker RA-02 (SX1278 433 MHz) */
        out->chip = LTV_CHIP_SX1278;
        out->band = LTV_BAND_433_ISM;
        out->pins.nss_gpio = 27;
        out->pins.sck_gpio = 18;
        out->pins.mosi_gpio = 23;
        out->pins.miso_gpio = 19;
        out->pins.rst_gpio = 14;
        out->pins.dio_irq_gpio = 26;
        out->spi_clock_hz = 1000000u;
        out->has_tcxo_dio3 = false;
        out->dio2_rf_switch = false;
        out->max_tx_power_dbm = 17;
        break;

    case LTV_BOARD_PRESET_CUSTOM_SX1262:
        out->chip = LTV_CHIP_SX1262;
        out->band = LTV_BAND_915_928;
        out->pins.nss_gpio = -1;
        out->pins.sck_gpio = -1;
        out->pins.mosi_gpio = -1;
        out->pins.miso_gpio = -1;
        out->pins.rst_gpio = -1;
        out->pins.dio_irq_gpio = -1;
        out->spi_clock_hz = 1000000u;
        out->max_tx_power_dbm = 22;
        break;

    case LTV_BOARD_PRESET_CUSTOM_SX1268:
    default:
        out->chip = LTV_CHIP_SX1268;
        out->band = LTV_BAND_433_ISM;
        out->pins.nss_gpio = 8;
        out->pins.sck_gpio = 9;
        out->pins.mosi_gpio = 10;
        out->pins.miso_gpio = 11;
        out->pins.rst_gpio = 12;
        out->pins.busy_gpio = 13;
        out->pins.dio_irq_gpio = 14;
        out->spi_clock_hz = 8000000u;
        out->has_tcxo_dio3 = true;
        out->tcxo_Mv = 1800u;
        out->dio2_rf_switch = true;
        out->max_tx_power_dbm = 22;
        break;
    }
}

void ltv_lora_make_band_plan(ltv_rf_band_t band, bool allow_wideband_433, ltv_band_plan_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->band = band;

    if (band == LTV_BAND_915_928) {
        /* 915-928 MHz AU/ANATEL:
         * Control channel at 915.5 MHz; 8 orthogonal 500 kHz burst channels
         * spaced by 1.2 MHz across 916.7 .. 925.1 MHz (all strictly inside 915-928 MHz). */
        out->ctrl_freq_hz = 915500000u;
        out->data_base_freq_hz = 916700000u;
        out->data_channel_step_hz = 1200000u;
        out->data_channel_count = 8u;

        /* Discovery uses BW500/SF8 (~180 ms max, -120 dBm) or fast SF7 on CTRL channel */
        out->discovery_mod = (ltv_lora_modulation_t){
            .freq_hz = out->ctrl_freq_hz,
            .bw_khz = 500u,
            .sf = 8u,
            .cr_denom = 5u,
            .tx_power_dbm = 14,
            .preamble_len = 8u,
            .explicit_header = true,
            .crc_enabled = true,
            .sync_word = 0x12u
        };

        /* Ideal target from specification: 915-928 MHz, BW 500 kHz, SF7, CR 4/5, Explicit, CRC On */
        out->burst_fast_mod = (ltv_lora_modulation_t){
            .freq_hz = out->data_base_freq_hz,
            .bw_khz = 500u,
            .sf = 7u,
            .cr_denom = 5u,
            .tx_power_dbm = 14,
            .preamble_len = 8u,
            .explicit_header = true,
            .crc_enabled = true,
            .sync_word = 0x12u
        };

        out->burst_medium_mod = out->burst_fast_mod;
        out->burst_medium_mod.sf = 8u;
        out->burst_medium_mod.tx_power_dbm = 17;

        out->burst_robust_mod = out->burst_fast_mod;
        out->burst_robust_mod.bw_khz = 250u;
        out->burst_robust_mod.sf = 9u;
        out->burst_robust_mod.cr_denom = 6u;
        out->burst_robust_mod.tx_power_dbm = 20;
    } else {
        /* 433.050 - 434.790 MHz ISM bench profile */
        out->ctrl_freq_hz = 433350000u;
        out->data_base_freq_hz = 433920000u;
        out->data_channel_step_hz = 500000u;
        out->data_channel_count = 1u;

        uint16_t fast_bw = allow_wideband_433 ? 500u : 250u;
        out->discovery_mod = (ltv_lora_modulation_t){
            .freq_hz = out->ctrl_freq_hz,
            .bw_khz = allow_wideband_433 ? 500u : 125u,
            .sf = 7u,
            .cr_denom = 5u,
            .tx_power_dbm = 7,
            .preamble_len = 8u,
            .explicit_header = true,
            .crc_enabled = true,
            .sync_word = 0x12u
        };

        out->burst_fast_mod = (ltv_lora_modulation_t){
            .freq_hz = out->data_base_freq_hz,
            .bw_khz = fast_bw,
            .sf = 7u,
            .cr_denom = 5u,
            .tx_power_dbm = 7,
            .preamble_len = 8u,
            .explicit_header = true,
            .crc_enabled = true,
            .sync_word = 0x12u
        };

        out->burst_medium_mod = out->burst_fast_mod;
        out->burst_medium_mod.bw_khz = 250u;
        out->burst_medium_mod.sf = 8u;
        out->burst_medium_mod.tx_power_dbm = 10;

        out->burst_robust_mod = out->burst_fast_mod;
        out->burst_robust_mod.bw_khz = 125u;
        out->burst_robust_mod.sf = 9u;
        out->burst_robust_mod.cr_denom = 6u;
        out->burst_robust_mod.tx_power_dbm = 14;
    }
}

uint32_t ltv_lora_select_data_freq(const ltv_band_plan_t *plan, uint16_t session_hash)
{
    if (!plan || plan->data_channel_count <= 1u) {
        return plan ? plan->data_base_freq_hz : 916700000u;
    }
    uint32_t idx = (uint32_t)(session_hash % plan->data_channel_count);
    return plan->data_base_freq_hz + idx * plan->data_channel_step_hz;
}

bool ltv_lora_validate_modulation(const ltv_board_config_t *board, const ltv_lora_modulation_t *mod)
{
    if (!board || !mod) {
        return false;
    }
    if (mod->bw_khz != 125u && mod->bw_khz != 250u && mod->bw_khz != 500u) {
        return false;
    }
    if (mod->sf < 7u || mod->sf > 12u) {
        return false;
    }
    if (mod->cr_denom < 5u || mod->cr_denom > 8u) {
        return false;
    }
    if (mod->preamble_len < 6u) {
        return false;
    }
    /* Chip frequency compatibility check */
    if (board->chip == LTV_CHIP_SX1278 || board->chip == LTV_CHIP_SX1268) {
        if (mod->freq_hz < 410000000u || mod->freq_hz > 525000000u) {
            return false;
        }
    } else if (board->chip == LTV_CHIP_SX1276) {
        if (mod->freq_hz < 860000000u || mod->freq_hz > 1020000000u) {
            return false;
        }
    } else if (board->chip == LTV_CHIP_SX1262) {
        /* SX1262 continuous synthesizer supports 150..960 MHz (RF front-end matched per board) */
        if (mod->freq_hz < 150000000u || mod->freq_hz > 960000000u) {
            return false;
        }
    }
    return true;
}

uint32_t ltv_lora_time_on_air_us(const ltv_lora_modulation_t *mod, uint8_t payload_len)
{
    if (!mod || (mod->bw_khz != 125u && mod->bw_khz != 250u && mod->bw_khz != 500u) ||
        mod->sf < 7u || mod->sf > 12u || mod->cr_denom < 5u || mod->cr_denom > 8u) {
        return 0u;
    }

    /* Symbol duration in microseconds: T_sym_us = (2^SF * 1000) / bw_khz.
     * Since 2^7 = 128 and bw_khz in {125, 250, 500}, keep quarter-microsecond precision
     * by multiplying by 4000 / bw_khz (exact integer!).
     * 4000 / 500 = 8; 4000 / 250 = 16; 4000 / 125 = 32. */
    uint32_t t_sym_q2_us = (1u << mod->sf) * (4000u / mod->bw_khz); /* in units of 0.25 us */

    /* Low Data Rate Optimization is mandatory when T_sym >= 16 ms (64000 quarter-us) */
    uint32_t de = (t_sym_q2_us >= 64000u) ? 1u : 0u;
    uint32_t ih = mod->explicit_header ? 0u : 1u;
    uint32_t crc = mod->crc_enabled ? 1u : 0u;
    uint32_t cr = (uint32_t)(mod->cr_denom - 4u); /* 1..4 */

    int32_t num = 8 * (int32_t)payload_len - 4 * (int32_t)mod->sf + 28 + 16 * (int32_t)crc - 20 * (int32_t)ih;
    int32_t den = 4 * ((int32_t)mod->sf - 2 * (int32_t)de);
    uint32_t payload_symb_nb = 8u;
    if (num > 0 && den > 0) {
        uint32_t ceil_div = (uint32_t)((num + den - 1) / den);
        payload_symb_nb += ceil_div * (cr + 4u);
    }

    /* Total symbols in quarter-symbols:
     * (preamble_len + 4.25 + payload_symb_nb) * 4 = 4*preamble + 17 + 4*payload_symb_nb */
    uint64_t total_q_symbols = 4ull * (uint64_t)mod->preamble_len + 17ull + 4ull * (uint64_t)payload_symb_nb;
    /* Multiply quarter-symbols by quarter-microseconds => 1/16th of a microsecond */
    uint64_t total_q16_us = total_q_symbols * (uint64_t)t_sym_q2_us;
    return (uint32_t)((total_q16_us + 8ull) / 16ull);
}
