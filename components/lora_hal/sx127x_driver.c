#include "lora_hal.h"
#include <string.h>

/* Semtech SX1276 (Heltec V2 915 MHz) & SX1278 (RA-02 433 MHz) Registers */
#define SX127X_REG_FIFO                  0x00u
#define SX127X_REG_OP_MODE               0x01u
#define SX127X_REG_FRF_MSB               0x06u
#define SX127X_REG_FRF_MID               0x07u
#define SX127X_REG_FRF_LSB               0x08u
#define SX127X_REG_PA_CONFIG             0x09u
#define SX127X_REG_OCP                   0x0Bu
#define SX127X_REG_LNA                   0x0Cu
#define SX127X_REG_FIFO_ADDR_PTR         0x0Du
#define SX127X_REG_FIFO_TX_BASE_ADDR     0x0Eu
#define SX127X_REG_FIFO_RX_BASE_ADDR     0x0Fu
#define SX127X_REG_FIFO_RX_CURRENT_ADDR  0x10u
#define SX127X_REG_IRQ_FLAGS             0x12u
#define SX127X_REG_RX_NB_BYTES           0x13u
#define SX127X_REG_PKT_SNR_VALUE         0x19u
#define SX127X_REG_PKT_RSSI_VALUE        0x1Au
#define SX127X_REG_MODEM_CONFIG_1        0x1Du
#define SX127X_REG_MODEM_CONFIG_2        0x1Eu
#define SX127X_REG_PREAMBLE_MSB          0x20u
#define SX127X_REG_PREAMBLE_LSB          0x21u
#define SX127X_REG_PAYLOAD_LENGTH        0x22u
#define SX127X_REG_MAX_PAYLOAD_LENGTH    0x23u
#define SX127X_REG_MODEM_CONFIG_3        0x26u
#define SX127X_REG_HIGH_BW_OPTIMIZE_1    0x36u /* Errata 2.1 for BW = 500 kHz */
#define SX127X_REG_SYNC_WORD             0x39u
#define SX127X_REG_HIGH_BW_OPTIMIZE_2    0x3Au /* Errata 2.1 for BW = 500 kHz */
#define SX127X_REG_VERSION               0x42u
#define SX127X_REG_PA_DAC                0x4Du

#define SX127X_OPMODE_LORA               0x80u
#define SX127X_OPMODE_LF_MODE            0x08u
#define SX127X_MODE_SLEEP                0x00u
#define SX127X_MODE_STDBY                0x01u
#define SX127X_MODE_TX                   0x03u
#define SX127X_MODE_RXCONTINUOUS         0x05u
#define SX127X_MODE_CAD                  0x07u

#define SX127X_IRQ_CAD_DETECTED          0x01u
#define SX127X_IRQ_CAD_DONE              0x04u
#define SX127X_IRQ_TX_DONE               0x08u
#define SX127X_IRQ_PAYLOAD_CRC_ERROR     0x20u
#define SX127X_IRQ_RX_DONE               0x40u

static ltv_radio_status_t sx127x_write_reg(ltv_sx127x_ctx_t *ctx, uint8_t reg, uint8_t val)
{
    uint8_t tx[2] = {(uint8_t)(reg | 0x80u), val};
    ctx->bus.set_nss(ctx->bus.ctx, 0);
    int rc = ctx->bus.spi_transfer(ctx->bus.ctx, tx, NULL, 2u);
    ctx->bus.set_nss(ctx->bus.ctx, 1);
    return (rc == 0) ? LTV_RADIO_OK : LTV_RADIO_ERR_BUS;
}

static ltv_radio_status_t sx127x_read_reg(ltv_sx127x_ctx_t *ctx, uint8_t reg, uint8_t *val)
{
    uint8_t tx[2] = {(uint8_t)(reg & 0x7Fu), 0x00u};
    uint8_t rx[2] = {0};
    ctx->bus.set_nss(ctx->bus.ctx, 0);
    int rc = ctx->bus.spi_transfer(ctx->bus.ctx, tx, rx, 2u);
    ctx->bus.set_nss(ctx->bus.ctx, 1);
    if (rc != 0) {
        return LTV_RADIO_ERR_BUS;
    }
    *val = rx[1];
    return LTV_RADIO_OK;
}

static uint8_t sx127x_base_opmode(const ltv_radio_hal_t *radio)
{
    return (uint8_t)(SX127X_OPMODE_LORA |
                     ((radio->board.band == LTV_BAND_433_ISM) ? SX127X_OPMODE_LF_MODE : 0x00u));
}

static ltv_radio_status_t sx127x_init_impl(ltv_radio_hal_t *radio)
{
    ltv_sx127x_ctx_t *ctx = (ltv_sx127x_ctx_t *)radio->impl;

    ctx->bus.set_nss(ctx->bus.ctx, 1);
    ctx->bus.set_rst(ctx->bus.ctx, 0);
    ctx->bus.delay_us(ctx->bus.ctx, 1000u);
    ctx->bus.set_rst(ctx->bus.ctx, 1);
    /* Preserve validated 10 ms settling delay from physical RA-02 bench */
    ctx->bus.delay_us(ctx->bus.ctx, 10000u);

    uint8_t ver = 0u;
    ltv_radio_status_t st = sx127x_read_reg(ctx, SX127X_REG_VERSION, &ver);
    if (st != LTV_RADIO_OK) {
        return st;
    }
    if (ver != 0x12u) {
        return LTV_RADIO_ERR_CHIP_ID;
    }

    uint8_t lf = (radio->board.band == LTV_BAND_433_ISM) ? SX127X_OPMODE_LF_MODE : 0x00u;
    /* FSK sleep -> LoRa sleep -> LoRa standby */
    st = sx127x_write_reg(ctx, SX127X_REG_OP_MODE, (uint8_t)(lf | SX127X_MODE_SLEEP));
    if (st != LTV_RADIO_OK) {
        return st;
    }
    ctx->bus.delay_us(ctx->bus.ctx, 2000u);

    st = sx127x_write_reg(ctx, SX127X_REG_OP_MODE, (uint8_t)(SX127X_OPMODE_LORA | lf | SX127X_MODE_SLEEP));
    if (st != LTV_RADIO_OK) {
        return st;
    }
    ctx->bus.delay_us(ctx->bus.ctx, 2000u);

    st = sx127x_write_reg(ctx, SX127X_REG_OP_MODE, (uint8_t)(SX127X_OPMODE_LORA | lf | SX127X_MODE_STDBY));
    if (st != LTV_RADIO_OK) {
        return st;
    }
    ctx->bus.delay_us(ctx->bus.ctx, 2000u);

    /* Full 256-byte FIFO shared between TX and RX in half-duplex */
    (void)sx127x_write_reg(ctx, SX127X_REG_FIFO_TX_BASE_ADDR, 0x00u);
    (void)sx127x_write_reg(ctx, SX127X_REG_FIFO_RX_BASE_ADDR, 0x00u);
    (void)sx127x_write_reg(ctx, SX127X_REG_MAX_PAYLOAD_LENGTH, LTV_LORA_MAX_PAYLOAD_BYTES);
    (void)sx127x_write_reg(ctx, SX127X_REG_LNA, 0x23u); /* Max LNA gain + LNA boost HF */

    ctx->initialized = true;
    ctx->in_rx = false;
    return LTV_RADIO_OK;
}

static ltv_radio_status_t sx127x_configure_impl(ltv_radio_hal_t *radio, const ltv_lora_modulation_t *mod)
{
    ltv_sx127x_ctx_t *ctx = (ltv_sx127x_ctx_t *)radio->impl;
    if (!ctx->initialized || !ltv_lora_validate_modulation(&radio->board, mod)) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }

    ltv_radio_status_t st = sx127x_write_reg(ctx, SX127X_REG_OP_MODE,
                                             (uint8_t)(sx127x_base_opmode(radio) | SX127X_MODE_STDBY));
    if (st != LTV_RADIO_OK) {
        return st;
    }
    ctx->in_rx = false;

    /* Frf = freq_hz * 2^19 / 32_000_000 */
    uint32_t frf = (uint32_t)(((uint64_t)mod->freq_hz << 19) / 32000000ull);
    (void)sx127x_write_reg(ctx, SX127X_REG_FRF_MSB, (uint8_t)(frf >> 16));
    (void)sx127x_write_reg(ctx, SX127X_REG_FRF_MID, (uint8_t)(frf >> 8));
    (void)sx127x_write_reg(ctx, SX127X_REG_FRF_LSB, (uint8_t)(frf & 0xFFu));

    /* PA_BOOST configuration (2..20 dBm) */
    int8_t pwr = mod->tx_power_dbm;
    if (pwr > radio->board.max_tx_power_dbm) {
        pwr = radio->board.max_tx_power_dbm;
    }
    if (pwr < 2) {
        pwr = 2;
    }
    if (pwr > 17) {
        (void)sx127x_write_reg(ctx, SX127X_REG_PA_DAC, 0x87u);
        (void)sx127x_write_reg(ctx, SX127X_REG_OCP, 0x31u); /* 140 mA */
        (void)sx127x_write_reg(ctx, SX127X_REG_PA_CONFIG, (uint8_t)(0x80u | (uint8_t)(pwr - 5)));
    } else {
        (void)sx127x_write_reg(ctx, SX127X_REG_PA_DAC, 0x84u);
        (void)sx127x_write_reg(ctx, SX127X_REG_OCP, 0x2Bu); /* 100 mA */
        (void)sx127x_write_reg(ctx, SX127X_REG_PA_CONFIG, (uint8_t)(0x80u | (uint8_t)(pwr - 2)));
    }

    /* RegModemConfig1: BW[7:4] (7=125, 8=250, 9=500) | CR[3:1] (1..4) | ImplicitHeader[0] */
    uint8_t bw_nibble = (mod->bw_khz == 500u) ? 9u : ((mod->bw_khz == 250u) ? 8u : 7u);
    uint8_t cr_bits = (uint8_t)(mod->cr_denom - 4u);
    uint8_t mc1 = (uint8_t)((bw_nibble << 4) | (cr_bits << 1) | (mod->explicit_header ? 0u : 1u));
    (void)sx127x_write_reg(ctx, SX127X_REG_MODEM_CONFIG_1, mc1);

    uint8_t mc2 = (uint8_t)((mod->sf << 4) | (mod->crc_enabled ? 0x04u : 0x00u));
    (void)sx127x_write_reg(ctx, SX127X_REG_MODEM_CONFIG_2, mc2);

    uint32_t t_sym_q2_us = (1u << mod->sf) * (4000u / mod->bw_khz);
    uint8_t mc3 = (uint8_t)(((t_sym_q2_us >= 64000u) ? 0x08u : 0x00u) | 0x04u /* AgcAutoOn */);
    (void)sx127x_write_reg(ctx, SX127X_REG_MODEM_CONFIG_3, mc3);

    /* Semtech SX1276/77/78 Errata 2.1: Sensitivity Optimization with a 500 kHz Bandwidth */
    if (mod->bw_khz == 500u) {
        (void)sx127x_write_reg(ctx, SX127X_REG_HIGH_BW_OPTIMIZE_1, 0x02u);
        (void)sx127x_write_reg(ctx, SX127X_REG_HIGH_BW_OPTIMIZE_2,
                               (mod->freq_hz >= 862000000u) ? 0x64u : 0x7Fu);
    } else {
        (void)sx127x_write_reg(ctx, SX127X_REG_HIGH_BW_OPTIMIZE_1, 0x03u);
    }

    (void)sx127x_write_reg(ctx, SX127X_REG_PREAMBLE_MSB, (uint8_t)(mod->preamble_len >> 8));
    (void)sx127x_write_reg(ctx, SX127X_REG_PREAMBLE_LSB, (uint8_t)(mod->preamble_len & 0xFFu));
    (void)sx127x_write_reg(ctx, SX127X_REG_SYNC_WORD, mod->sync_word);

    radio->active_mod = *mod;
    radio->active_mod.tx_power_dbm = pwr;
    return LTV_RADIO_OK;
}

static ltv_radio_status_t sx127x_cad_check_impl(ltv_radio_hal_t *radio, bool *channel_busy)
{
    ltv_sx127x_ctx_t *ctx = (ltv_sx127x_ctx_t *)radio->impl;
    if (!ctx->initialized || !channel_busy) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }

    (void)sx127x_write_reg(ctx, SX127X_REG_OP_MODE, (uint8_t)(sx127x_base_opmode(radio) | SX127X_MODE_STDBY));
    (void)sx127x_write_reg(ctx, SX127X_REG_IRQ_FLAGS, 0xFFu);
    (void)sx127x_write_reg(ctx, SX127X_REG_OP_MODE, (uint8_t)(sx127x_base_opmode(radio) | SX127X_MODE_CAD));

    for (uint32_t i = 0; i < 500u; ++i) {
        uint8_t irq = 0u;
        ltv_radio_status_t st = sx127x_read_reg(ctx, SX127X_REG_IRQ_FLAGS, &irq);
        if (st != LTV_RADIO_OK) {
            return st;
        }
        if ((irq & SX127X_IRQ_CAD_DONE) != 0u) {
            *channel_busy = ((irq & SX127X_IRQ_CAD_DETECTED) != 0u);
            (void)sx127x_write_reg(ctx, SX127X_REG_IRQ_FLAGS, 0xFFu);
            if (ctx->in_rx) {
                (void)radio->start_rx_continuous(radio);
            }
            return LTV_RADIO_OK;
        }
        ctx->bus.delay_us(ctx->bus.ctx, 100u);
    }
    return LTV_RADIO_ERR_TIMEOUT;
}

static ltv_radio_status_t sx127x_transmit_impl(ltv_radio_hal_t *radio, const uint8_t *payload,
                                               uint8_t len, uint32_t timeout_ms)
{
    ltv_sx127x_ctx_t *ctx = (ltv_sx127x_ctx_t *)radio->impl;
    if (!ctx->initialized || (!payload && len > 0u)) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }

    (void)sx127x_write_reg(ctx, SX127X_REG_OP_MODE, (uint8_t)(sx127x_base_opmode(radio) | SX127X_MODE_STDBY));
    ctx->in_rx = false;
    (void)sx127x_write_reg(ctx, SX127X_REG_IRQ_FLAGS, 0xFFu);
    (void)sx127x_write_reg(ctx, SX127X_REG_FIFO_ADDR_PTR, 0x00u);
    (void)sx127x_write_reg(ctx, SX127X_REG_PAYLOAD_LENGTH, len);

    if (len > 0u) {
        uint8_t tx_buf[1u + LTV_LORA_MAX_PAYLOAD_BYTES];
        tx_buf[0] = (uint8_t)(SX127X_REG_FIFO | 0x80u);
        memcpy(&tx_buf[1], payload, len);
        ctx->bus.set_nss(ctx->bus.ctx, 0);
        int rc = ctx->bus.spi_transfer(ctx->bus.ctx, tx_buf, NULL, 1u + (size_t)len);
        ctx->bus.set_nss(ctx->bus.ctx, 1);
        if (rc != 0) {
            return LTV_RADIO_ERR_BUS;
        }
    }

    (void)sx127x_write_reg(ctx, SX127X_REG_OP_MODE, (uint8_t)(sx127x_base_opmode(radio) | SX127X_MODE_TX));

    uint32_t loops = (timeout_ms > 0u ? timeout_ms : 1000u) * 5u;
    for (uint32_t i = 0; i <= loops; ++i) {
        uint8_t irq = 0u;
        ltv_radio_status_t st = sx127x_read_reg(ctx, SX127X_REG_IRQ_FLAGS, &irq);
        if (st != LTV_RADIO_OK) {
            return st;
        }
        if ((irq & SX127X_IRQ_TX_DONE) != 0u) {
            (void)sx127x_write_reg(ctx, SX127X_REG_IRQ_FLAGS, 0xFFu);
            return LTV_RADIO_OK;
        }
        ctx->bus.delay_us(ctx->bus.ctx, 200u);
    }
    (void)sx127x_write_reg(ctx, SX127X_REG_OP_MODE, (uint8_t)(sx127x_base_opmode(radio) | SX127X_MODE_STDBY));
    return LTV_RADIO_ERR_TIMEOUT;
}

static ltv_radio_status_t sx127x_start_rx_impl(ltv_radio_hal_t *radio)
{
    ltv_sx127x_ctx_t *ctx = (ltv_sx127x_ctx_t *)radio->impl;
    if (!ctx->initialized) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }
    (void)sx127x_write_reg(ctx, SX127X_REG_IRQ_FLAGS, 0xFFu);
    (void)sx127x_write_reg(ctx, SX127X_REG_FIFO_ADDR_PTR, 0x00u);
    ltv_radio_status_t st = sx127x_write_reg(
        ctx, SX127X_REG_OP_MODE, (uint8_t)(sx127x_base_opmode(radio) | SX127X_MODE_RXCONTINUOUS));
    if (st == LTV_RADIO_OK) {
        ctx->in_rx = true;
    }
    return st;
}

static ltv_radio_status_t sx127x_poll_rx_impl(ltv_radio_hal_t *radio, uint8_t *buf,
                                              size_t buf_cap, ltv_rx_result_t *out)
{
    ltv_sx127x_ctx_t *ctx = (ltv_sx127x_ctx_t *)radio->impl;
    if (!ctx->initialized || !out) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    uint8_t irq = 0u;
    ltv_radio_status_t st = sx127x_read_reg(ctx, SX127X_REG_IRQ_FLAGS, &irq);
    if (st != LTV_RADIO_OK) {
        return st;
    }
    if ((irq & SX127X_IRQ_RX_DONE) == 0u) {
        return LTV_RADIO_OK;
    }

    (void)sx127x_write_reg(ctx, SX127X_REG_IRQ_FLAGS, 0xFFu);
    if ((irq & SX127X_IRQ_PAYLOAD_CRC_ERROR) != 0u) {
        out->crc_error = true;
        return LTV_RADIO_ERR_CRC;
    }

    uint8_t nb_bytes = 0u;
    uint8_t cur_addr = 0u;
    (void)sx127x_read_reg(ctx, SX127X_REG_RX_NB_BYTES, &nb_bytes);
    (void)sx127x_read_reg(ctx, SX127X_REG_FIFO_RX_CURRENT_ADDR, &cur_addr);
    if ((size_t)nb_bytes > buf_cap) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }

    (void)sx127x_write_reg(ctx, SX127X_REG_FIFO_ADDR_PTR, cur_addr);
    if (nb_bytes > 0u && buf) {
        uint8_t tx_rd[1u + LTV_LORA_MAX_PAYLOAD_BYTES] = {0};
        uint8_t rx_rd[1u + LTV_LORA_MAX_PAYLOAD_BYTES] = {0};
        tx_rd[0] = (uint8_t)(SX127X_REG_FIFO & 0x7Fu);
        ctx->bus.set_nss(ctx->bus.ctx, 0);
        int rc = ctx->bus.spi_transfer(ctx->bus.ctx, tx_rd, rx_rd, 1u + (size_t)nb_bytes);
        ctx->bus.set_nss(ctx->bus.ctx, 1);
        if (rc != 0) {
            return LTV_RADIO_ERR_BUS;
        }
        memcpy(buf, &rx_rd[1], nb_bytes);
    }

    uint8_t raw_snr = 0u;
    uint8_t raw_rssi = 0u;
    (void)sx127x_read_reg(ctx, SX127X_REG_PKT_SNR_VALUE, &raw_snr);
    (void)sx127x_read_reg(ctx, SX127X_REG_PKT_RSSI_VALUE, &raw_rssi);
    int8_t snr_db = (int8_t)(((int8_t)raw_snr) / 4);
    int16_t rssi_offset = (radio->board.band == LTV_BAND_433_ISM) ? -164 : -157;
    out->snr_db = snr_db;
    out->rssi_dbm = (int16_t)(rssi_offset + (int16_t)raw_rssi + ((snr_db < 0) ? snr_db : 0));
    out->packet_received = true;
    out->length = nb_bytes;
    return LTV_RADIO_OK;
}

static ltv_radio_status_t sx127x_standby_impl(ltv_radio_hal_t *radio)
{
    ltv_sx127x_ctx_t *ctx = (ltv_sx127x_ctx_t *)radio->impl;
    ctx->in_rx = false;
    return sx127x_write_reg(ctx, SX127X_REG_OP_MODE, (uint8_t)(sx127x_base_opmode(radio) | SX127X_MODE_STDBY));
}

static ltv_radio_status_t sx127x_sleep_impl(ltv_radio_hal_t *radio)
{
    ltv_sx127x_ctx_t *ctx = (ltv_sx127x_ctx_t *)radio->impl;
    ctx->in_rx = false;
    return sx127x_write_reg(ctx, SX127X_REG_OP_MODE, (uint8_t)(sx127x_base_opmode(radio) | SX127X_MODE_SLEEP));
}

ltv_radio_status_t ltv_sx127x_bind(ltv_radio_hal_t *hal, ltv_sx127x_ctx_t *ctx,
                                   const ltv_board_config_t *board, const ltv_bus_port_t *bus)
{
    if (!hal || !ctx || !board || !bus || !bus->spi_transfer || !bus->set_nss || !bus->set_rst || !bus->delay_us) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }
    memset(hal, 0, sizeof(*hal));
    memset(ctx, 0, sizeof(*ctx));
    ctx->bus = *bus;
    hal->impl = ctx;
    hal->board = *board;
    hal->init = sx127x_init_impl;
    hal->configure = sx127x_configure_impl;
    hal->cad_check = sx127x_cad_check_impl;
    hal->transmit = sx127x_transmit_impl;
    hal->start_rx_continuous = sx127x_start_rx_impl;
    hal->poll_rx = sx127x_poll_rx_impl;
    hal->standby = sx127x_standby_impl;
    hal->sleep = sx127x_sleep_impl;
    return LTV_RADIO_OK;
}
