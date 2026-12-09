#include "lora_hal.h"
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "sdkconfig.h"
#define SX126X_DIAG(...) ESP_LOGE("sx126x", __VA_ARGS__)
#else
#define SX126X_DIAG(...) ((void)0)
#endif

/* Semtech SX1261/SX1262/SX1268 Opcodes & Registers */
#define SX126X_CMD_SET_SLEEP              0x84u
#define SX126X_CMD_SET_STANDBY            0x80u
#define SX126X_CMD_SET_TX                 0x83u
#define SX126X_CMD_SET_RX                 0x82u
#define SX126X_CMD_SET_CAD                0xC5u
#define SX126X_CMD_SET_PACKET_TYPE        0x8Au
#define SX126X_CMD_SET_RF_FREQUENCY       0x86u
#define SX126X_CMD_SET_PA_CONFIG          0x95u
#define SX126X_CMD_SET_TX_PARAMS          0x8Eu
#define SX126X_CMD_SET_BUFFER_BASE_ADDR   0x8Fu
#define SX126X_CMD_SET_MODULATION_PARAMS  0x8Bu
#define SX126X_CMD_SET_PACKET_PARAMS      0x8Cu
#define SX126X_CMD_SET_CAD_PARAMS         0x88u
#define SX126X_CMD_SET_DIO_IRQ_PARAMS     0x08u
#define SX126X_CMD_GET_IRQ_STATUS         0x12u
#define SX126X_CMD_CLR_IRQ_STATUS         0x02u
#define SX126X_CMD_SET_DIO2_RF_SWITCH     0x9Du
#define SX126X_CMD_SET_DIO3_TCXO_CTRL     0x97u
#define SX126X_CMD_CALIBRATE_IMAGE        0x98u
#define SX126X_CMD_WRITE_REGISTER         0x0Du
#define SX126X_CMD_READ_REGISTER          0x1Du
#define SX126X_CMD_WRITE_BUFFER           0x0Eu
#define SX126X_CMD_READ_BUFFER            0x1Eu
#define SX126X_CMD_GET_RX_BUFFER_STATUS   0x13u
#define SX126X_CMD_GET_PACKET_STATUS      0x14u

#define SX126X_REG_LORA_SYNC_WORD_MSB     0x0740u
#define SX126X_REG_TX_MODULATION          0x0889u /* Datasheet 15.1: 500 kHz modulation quality */
#define SX126X_REG_RX_GAIN                0x08ACu /* Boosted RX gain = 0x96 */

#define SX126X_IRQ_TX_DONE                (1u << 0)
#define SX126X_IRQ_RX_DONE                (1u << 1)
#define SX126X_IRQ_HEADER_ERR             (1u << 5)
#define SX126X_IRQ_CRC_ERR                (1u << 6)
#define SX126X_IRQ_CAD_DONE               (1u << 7)
#define SX126X_IRQ_CAD_DETECTED           (1u << 8)
#define SX126X_IRQ_TIMEOUT                (1u << 9)

static ltv_radio_status_t sx126x_wait_busy(ltv_sx126x_ctx_t *ctx)
{
    if (!ctx->bus.get_busy) {
        return LTV_RADIO_OK;
    }
    for (uint32_t i = 0; i < 20000u; ++i) {
        if (ctx->bus.get_busy(ctx->bus.ctx) == 0) {
            return LTV_RADIO_OK;
        }
        ctx->bus.delay_us(ctx->bus.ctx, 10u);
    }
    return LTV_RADIO_ERR_TIMEOUT;
}

static ltv_radio_status_t sx126x_xfer(ltv_sx126x_ctx_t *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    ltv_radio_status_t st = sx126x_wait_busy(ctx);
    if (st != LTV_RADIO_OK) {
        SX126X_DIAG("SPI BUSY timeout before opcode=0x%02x st=%d", tx[0], (int)st);
        return st;
    }
    ctx->bus.set_nss(ctx->bus.ctx, 0);
    int rc = ctx->bus.spi_transfer(ctx->bus.ctx, tx, rx, len);
    ctx->bus.set_nss(ctx->bus.ctx, 1);
    /* BUSY can assert up to 600 ns after NSS rises. Do not let the next
     * pre-command BUSY check race that edge (Semtech SX1261/2 SPI timing). */
    ctx->bus.delay_us(ctx->bus.ctx, 1u);
    if (rc != 0) SX126X_DIAG("SPI transfer failed opcode=0x%02x rc=%d", tx[0], rc);
    return (rc == 0) ? LTV_RADIO_OK : LTV_RADIO_ERR_BUS;
}

static ltv_radio_status_t sx126x_write_reg(ltv_sx126x_ctx_t *ctx, uint16_t addr, const uint8_t *val, size_t n)
{
    if (n > 8u) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }
    uint8_t tx[11];
    tx[0] = SX126X_CMD_WRITE_REGISTER;
    tx[1] = (uint8_t)(addr >> 8);
    tx[2] = (uint8_t)(addr & 0xFFu);
    memcpy(&tx[3], val, n);
    return sx126x_xfer(ctx, tx, NULL, 3u + n);
}

static ltv_radio_status_t sx126x_read_reg(ltv_sx126x_ctx_t *ctx, uint16_t addr, uint8_t *out, size_t n)
{
    if (n > 8u) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }
    uint8_t tx[12] = {0};
    uint8_t rx[12] = {0};
    tx[0] = SX126X_CMD_READ_REGISTER;
    tx[1] = (uint8_t)(addr >> 8);
    tx[2] = (uint8_t)(addr & 0xFFu);
    ltv_radio_status_t st = sx126x_xfer(ctx, tx, rx, 4u + n);
    if (st == LTV_RADIO_OK) {
        memcpy(out, &rx[4], n);
    }
    return st;
}

static ltv_radio_status_t sx126x_read_buffer(ltv_sx126x_ctx_t *ctx, uint8_t offset,
                                               uint8_t *out, uint8_t len)
{
    if (len && !out) return LTV_RADIO_ERR_INVALID_ARG;
    if (!len) return LTV_RADIO_OK;
    uint8_t tx[3u + LTV_LORA_MAX_PAYLOAD_BYTES] = {0};
    uint8_t rx[3u + LTV_LORA_MAX_PAYLOAD_BYTES] = {0};
    tx[0] = SX126X_CMD_READ_BUFFER;
    tx[1] = offset;
    ltv_radio_status_t st = sx126x_xfer(ctx, tx, rx, 3u + (size_t)len);
    if (st == LTV_RADIO_OK) memcpy(out, rx + 3u, len);
    return st;
}

static ltv_radio_status_t sx126x_get_irq(ltv_sx126x_ctx_t *ctx, uint16_t *irq_out)
{
    uint8_t tx[4] = {SX126X_CMD_GET_IRQ_STATUS, 0u, 0u, 0u};
    uint8_t rx[4] = {0};
    ltv_radio_status_t st = sx126x_xfer(ctx, tx, rx, sizeof(tx));
    if (st == LTV_RADIO_OK && irq_out) {
        *irq_out = (uint16_t)(((uint16_t)rx[2] << 8) | rx[3]);
    }
    return st;
}

static ltv_radio_status_t sx126x_clear_irq(ltv_sx126x_ctx_t *ctx, uint16_t mask)
{
    uint8_t tx[3] = {SX126X_CMD_CLR_IRQ_STATUS, (uint8_t)(mask >> 8), (uint8_t)(mask & 0xFFu)};
    return sx126x_xfer(ctx, tx, NULL, sizeof(tx));
}

static ltv_radio_status_t sx126x_init_impl(ltv_radio_hal_t *radio)
{
    ltv_sx126x_ctx_t *ctx = (ltv_sx126x_ctx_t *)radio->impl;

    /* Hardware reset pulse */
    ctx->bus.set_nss(ctx->bus.ctx, 1);
    ctx->bus.set_rst(ctx->bus.ctx, 0);
    ctx->bus.delay_us(ctx->bus.ctx, 1000u);
    ctx->bus.set_rst(ctx->bus.ctx, 1);
    ctx->bus.delay_us(ctx->bus.ctx, 5000u);

    /* Standby RC */
    uint8_t cmd_stdby[2] = {SX126X_CMD_SET_STANDBY, 0x00u};
    ltv_radio_status_t st = sx126x_xfer(ctx, cmd_stdby, NULL, sizeof(cmd_stdby));
    if (st != LTV_RADIO_OK) {
        return st;
    }

    /* Heltec V3 & V4 wire DIO3 to a 1.8V TCXO */
    if (radio->board.has_tcxo_dio3) {
        static const uint16_t tcxo_mv[] = {1600,1700,1800,2200,2400,2700,3000,3300};
        uint8_t tcxo_v = 0u;
        while (tcxo_v < sizeof(tcxo_mv)/sizeof(tcxo_mv[0]) &&
               tcxo_mv[tcxo_v] != radio->board.tcxo_Mv) ++tcxo_v;
        if (tcxo_v == sizeof(tcxo_mv)/sizeof(tcxo_mv[0]))
            return LTV_RADIO_ERR_INVALID_ARG;
        /* Timeout 5 ms => 5000 / 15.625 = 320 (0x000140) */
        uint8_t cmd_tcxo[5] = {SX126X_CMD_SET_DIO3_TCXO_CTRL, tcxo_v, 0x00u, 0x01u, 0x40u};
        st = sx126x_xfer(ctx, cmd_tcxo, NULL, sizeof(cmd_tcxo));
        if (st != LTV_RADIO_OK) {
            return st;
        }
    }

    if (radio->board.dio2_rf_switch) {
        uint8_t cmd_rfsw[2] = {SX126X_CMD_SET_DIO2_RF_SWITCH, 0x01u};
        st = sx126x_xfer(ctx, cmd_rfsw, NULL, sizeof(cmd_rfsw));
        if (st != LTV_RADIO_OK) {
            return st;
        }
    }

    /* Packet type = LoRa (0x01) */
    uint8_t cmd_pkt[2] = {SX126X_CMD_SET_PACKET_TYPE, 0x01u};
    st = sx126x_xfer(ctx, cmd_pkt, NULL, sizeof(cmd_pkt));
    if (st != LTV_RADIO_OK) {
        return st;
    }

    /* Calibrate image rejection for 902-928 MHz (0xE1, 0xE9) or 430-440 MHz (0x6B, 0x6F) */
    uint8_t cal_img[3] = {
        SX126X_CMD_CALIBRATE_IMAGE,
        (radio->board.band == LTV_BAND_915_928) ? 0xE1u : 0x6Bu,
        (radio->board.band == LTV_BAND_915_928) ? 0xE9u : 0x6Fu
    };
    st = sx126x_xfer(ctx, cal_img, NULL, sizeof(cal_img));
    if (st != LTV_RADIO_OK) {
        return st;
    }

    /* Base addresses TX=0x00, RX=0x00 so full 255-byte payloads work seamlessly in half-duplex */
    uint8_t cmd_buf[3] = {SX126X_CMD_SET_BUFFER_BASE_ADDR, 0x00u, 0x00u};
    st = sx126x_xfer(ctx, cmd_buf, NULL, sizeof(cmd_buf));
    if (st != LTV_RADIO_OK) {
        return st;
    }

    /* Enable SX126x Boosted RX Gain (+3 dB sensitivity improvement for opportunistic links) */
    uint8_t rx_boost = 0x96u;
    st = sx126x_write_reg(ctx, SX126X_REG_RX_GAIN, &rx_boost, 1u);
    if (st != LTV_RADIO_OK) {
        return st;
    }

    /* Readback proves SPI is not merely returning success for writes. */
    uint8_t gain_readback = 0u;
    st = sx126x_read_reg(ctx, SX126X_REG_RX_GAIN, &gain_readback, 1u);
    if (st != LTV_RADIO_OK) return st;
    if (gain_readback != rx_boost) return LTV_RADIO_ERR_CHIP_ID;

    ctx->initialized = true;
    ctx->in_rx = false;
    return LTV_RADIO_OK;
}

static ltv_radio_status_t sx126x_configure_impl(ltv_radio_hal_t *radio, const ltv_lora_modulation_t *mod)
{
    ltv_sx126x_ctx_t *ctx = (ltv_sx126x_ctx_t *)radio->impl;
    if (!ctx->initialized || !ltv_lora_validate_modulation(&radio->board, mod)) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }

    /* Standby XOSC/RC before changing modulation */
    uint8_t cmd_stdby[2] = {SX126X_CMD_SET_STANDBY, 0x00u};
    ltv_radio_status_t st = sx126x_xfer(ctx, cmd_stdby, NULL, sizeof(cmd_stdby));
    if (st != LTV_RADIO_OK) {
        return st;
    }
    ctx->in_rx = false;

    /* RF Frequency = freq_hz * 2^25 / 32_000_000 */
    uint32_t rf_steps = (uint32_t)(((uint64_t)mod->freq_hz << 25) / 32000000ull);
    uint8_t cmd_freq[5] = {
        SX126X_CMD_SET_RF_FREQUENCY,
        (uint8_t)(rf_steps >> 24),
        (uint8_t)(rf_steps >> 16),
        (uint8_t)(rf_steps >> 8),
        (uint8_t)(rf_steps & 0xFFu)
    };
    st = sx126x_xfer(ctx, cmd_freq, NULL, sizeof(cmd_freq));
    if (st != LTV_RADIO_OK) {
        return st;
    }

    /* PA Config for SX1262 / SX1268 high-efficiency PA (+22 dBm capable: paDutyCycle=0x04, hpMax=0x07, deviceSel=0x00, paLut=0x01) */
    int8_t pwr = mod->tx_power_dbm;
    if (pwr > radio->board.max_tx_power_dbm) {
        pwr = radio->board.max_tx_power_dbm;
    }
    if (pwr < 2) {
        pwr = 2;
    }
    uint8_t cmd_pa[5] = {SX126X_CMD_SET_PA_CONFIG, 0x04u, 0x07u, 0x00u, 0x01u};
    st = sx126x_xfer(ctx, cmd_pa, NULL, sizeof(cmd_pa));
    if (st != LTV_RADIO_OK) {
        return st;
    }

    uint8_t cmd_txp[3] = {SX126X_CMD_SET_TX_PARAMS, (uint8_t)pwr, 0x04u /* 200 us ramp */};
    st = sx126x_xfer(ctx, cmd_txp, NULL, sizeof(cmd_txp));
    if (st != LTV_RADIO_OK) {
        return st;
    }

    /* Bandwidth code: 125 kHz = 0x04, 250 kHz = 0x05, 500 kHz = 0x06 */
    uint8_t bw_reg = (mod->bw_khz == 500u) ? 0x06u : ((mod->bw_khz == 250u) ? 0x05u : 0x04u);
    uint8_t cr_reg = (uint8_t)(mod->cr_denom - 4u); /* 0x01 => 4/5 .. 0x04 => 4/8 */
    uint32_t t_sym_q2_us = (1u << mod->sf) * (4000u / mod->bw_khz);
    uint8_t ldro = (t_sym_q2_us >= 64000u) ? 0x01u : 0x00u;

    uint8_t cmd_mod[5] = {SX126X_CMD_SET_MODULATION_PARAMS, mod->sf, bw_reg, cr_reg, ldro};
    st = sx126x_xfer(ctx, cmd_mod, NULL, sizeof(cmd_mod));
    if (st != LTV_RADIO_OK) {
        return st;
    }

    /* Semtech SX1262 Datasheet Section 15.1: 500 kHz LoRa Modulation Quality Workaround */
    uint8_t tx_mod_val = 0x04u;
    st = sx126x_read_reg(ctx, SX126X_REG_TX_MODULATION, &tx_mod_val, 1u);
    if (st != LTV_RADIO_OK) return st;
    if (mod->bw_khz == 500u) {
        tx_mod_val = (uint8_t)(tx_mod_val & ~(1u << 2));
    } else {
        tx_mod_val = (uint8_t)(tx_mod_val | (1u << 2));
    }
    st = sx126x_write_reg(ctx, SX126X_REG_TX_MODULATION, &tx_mod_val, 1u);
    if (st != LTV_RADIO_OK) {
        return st;
    }

    /* Map 1-byte sync word (0x12 private / 0x34 public) to SX126x 2-byte sync word */
    uint8_t sw[2] = {
        (uint8_t)(((mod->sync_word & 0xF0u) | 0x04u)),
        (uint8_t)((((mod->sync_word & 0x0Fu) << 4) | 0x04u))
    };
    st = sx126x_write_reg(ctx, SX126X_REG_LORA_SYNC_WORD_MSB, sw, 2u);
    if (st != LTV_RADIO_OK) {
        return st;
    }

    /* Default PacketParams for RX up to 255 bytes */
    uint8_t cmd_pktp[7] = {
        SX126X_CMD_SET_PACKET_PARAMS,
        (uint8_t)(mod->preamble_len >> 8),
        (uint8_t)(mod->preamble_len & 0xFFu),
        mod->explicit_header ? 0x00u : 0x01u,
        LTV_LORA_MAX_PAYLOAD_BYTES,
        mod->crc_enabled ? 0x01u : 0x00u,
        0x00u /* Standard IQ */
    };
    st = sx126x_xfer(ctx, cmd_pktp, NULL, sizeof(cmd_pktp));
    if (st != LTV_RADIO_OK) {
        return st;
    }

    radio->active_mod = *mod;
    radio->active_mod.tx_power_dbm = pwr;
    return LTV_RADIO_OK;
}

static ltv_radio_status_t sx126x_cad_check_impl(ltv_radio_hal_t *radio, bool *channel_busy)
{
    ltv_sx126x_ctx_t *ctx = (ltv_sx126x_ctx_t *)radio->impl;
    if (!ctx->initialized || !channel_busy) return LTV_RADIO_ERR_INVALID_ARG;
    *channel_busy = false;
    const bool restore_rx = ctx->in_rx;
    uint16_t irq = 0u;
    const char *stage = "standby";
    uint8_t cmd_stdby[2] = {SX126X_CMD_SET_STANDBY, 0x00u};
    /* Explicit RX -> STDBY_RC -> CAD transition. Do not assume that
     * SetCadParams is accepted while continuous reception is active. */
    ltv_radio_status_t st = sx126x_xfer(ctx, cmd_stdby, NULL, sizeof(cmd_stdby));
    if (st != LTV_RADIO_OK) goto failed;
    ctx->in_rx = false;
    if (ctx->bus.set_fem_mode) ctx->bus.set_fem_mode(ctx->bus.ctx, true, false);

    uint16_t irq_mask = (uint16_t)(SX126X_IRQ_CAD_DONE | SX126X_IRQ_CAD_DETECTED);
    uint8_t cmd_irq[9] = {
        SX126X_CMD_SET_DIO_IRQ_PARAMS,
        (uint8_t)(irq_mask >> 8), (uint8_t)irq_mask,
        (uint8_t)(irq_mask >> 8), (uint8_t)irq_mask, 0u, 0u, 0u, 0u
    };
    stage = "irq_config";
    st = sx126x_xfer(ctx, cmd_irq, NULL, sizeof(cmd_irq));
    if (st != LTV_RADIO_OK) goto failed;
    stage = "irq_clear";
    st = sx126x_clear_irq(ctx, 0xFFFFu);
    if (st != LTV_RADIO_OK) goto failed;
    uint8_t peak = (uint8_t)(radio->active_mod.sf + 15u);
    uint8_t cmd_cadp[8] = {SX126X_CMD_SET_CAD_PARAMS, 0x01u, peak, 10u, 0x00u, 0u, 0u, 0u};
    stage = "params";
    st = sx126x_xfer(ctx, cmd_cadp, NULL, sizeof(cmd_cadp));
    if (st != LTV_RADIO_OK) goto failed;
    uint8_t cmd_cad[1] = {SX126X_CMD_SET_CAD};
    stage = "start";
    st = sx126x_xfer(ctx, cmd_cad, NULL, sizeof(cmd_cad));
    if (st != LTV_RADIO_OK) goto failed;
    stage = "poll";
    /* 2-symbol CAD; allow at least 50 ms plus four symbol periods.
     * Slow SF12/BW125 also receives a sufficient bounded poll budget. */
    uint32_t sym_us = ((1u << radio->active_mod.sf) * 1000u) / radio->active_mod.bw_khz;
    uint32_t loops = (50000u + 4u * sym_us) / 100u;
    for (uint32_t k = 0; k < loops; ++k) {
        st = sx126x_get_irq(ctx, &irq);
        if (st != LTV_RADIO_OK) goto failed;
        if (irq & SX126X_IRQ_CAD_DONE) {
            *channel_busy = (irq & SX126X_IRQ_CAD_DETECTED) != 0u;
            stage = "done_clear";
            st = sx126x_clear_irq(ctx, 0xFFFFu);
            if (st != LTV_RADIO_OK) goto failed;
            if (restore_rx) {
                stage = "restore_rx";
                st = radio->start_rx_continuous(radio);
                if (st != LTV_RADIO_OK) goto failed;
            } else if (ctx->bus.set_fem_mode) {
                ctx->bus.set_fem_mode(ctx->bus.ctx, false, false);
            }
            return LTV_RADIO_OK;
        }
        ctx->bus.delay_us(ctx->bus.ctx, 100u);
    }
    st = LTV_RADIO_ERR_TIMEOUT;
failed:
    /* Diagnostics before cleanup. GetStatus is best effort, never replaces
     * the original status. 0xFF means no usable status byte. */
#ifdef ESP_PLATFORM
    {
        uint8_t status_tx[2] = {0xC0u, 0u}, status_rx[2] = {0u, 0xFFu};
        ltv_radio_status_t ds = sx126x_xfer(ctx, status_tx, status_rx, sizeof(status_tx));
        SX126X_DIAG("CAD_FAIL stage=%s st=%d irq=0x%04x status=0x%02x status_read=%d was_rx=%u",
                    stage, (int)st, irq, status_rx[1], (int)ds, restore_rx);
    }
#else
    (void)stage;
#endif
    if (ctx->bus.set_fem_mode) ctx->bus.set_fem_mode(ctx->bus.ctx, false, false);
    (void)sx126x_xfer(ctx, cmd_stdby, NULL, sizeof(cmd_stdby));
    ctx->in_rx = false;
    return st;
}

static ltv_radio_status_t sx126x_transmit_impl(ltv_radio_hal_t *radio, const uint8_t *payload,
                                               uint8_t len, uint32_t timeout_ms)
{
    ltv_sx126x_ctx_t *ctx = (ltv_sx126x_ctx_t *)radio->impl;
    if (!ctx->initialized || (!payload && len > 0u)) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }

    uint8_t cmd_stdby[2] = {SX126X_CMD_SET_STANDBY, 0x00u};
    ltv_radio_status_t st = sx126x_xfer(ctx, cmd_stdby, NULL, sizeof(cmd_stdby));
    if (st != LTV_RADIO_OK) {
        return st;
    }
    ctx->in_rx = false;

    /* Write payload into SX126x buffer at offset 0x00 */
    uint8_t tx_buf[2u + LTV_LORA_MAX_PAYLOAD_BYTES];
    tx_buf[0] = SX126X_CMD_WRITE_BUFFER;
    tx_buf[1] = 0x00u;
    if (len > 0u) {
        memcpy(&tx_buf[2], payload, len);
    }
    st = sx126x_xfer(ctx, tx_buf, NULL, 2u + (size_t)len);
    if (st != LTV_RADIO_OK) {
        return st;
    }
#if defined(ESP_PLATFORM) && defined(CONFIG_LTV_BENCH_USB_SESSION)
    /* Check the exact bytes staged in radio memory before enabling TX. */
    uint8_t verify[LTV_LORA_MAX_PAYLOAD_BYTES];
    st = sx126x_read_buffer(ctx, 0u, verify, len);
    if (st != LTV_RADIO_OK || (len && memcmp(verify, payload, len) != 0)) {
        SX126X_DIAG("TX_FIFO_VERIFY_FAIL len=%u st=%d", len, (int)st);
        return st != LTV_RADIO_OK ? st : LTV_RADIO_ERR_BUS;
    }
    ESP_LOGI("sx126x", "TX_FIFO_VERIFY_PASS len=%u", len);
#endif

    uint8_t cmd_pktp[7] = {
        SX126X_CMD_SET_PACKET_PARAMS,
        (uint8_t)(radio->active_mod.preamble_len >> 8),
        (uint8_t)(radio->active_mod.preamble_len & 0xFFu),
        radio->active_mod.explicit_header ? 0x00u : 0x01u,
        len,
        radio->active_mod.crc_enabled ? 0x01u : 0x00u,
        0x00u
    };
    st = sx126x_xfer(ctx, cmd_pktp, NULL, sizeof(cmd_pktp));
    if (st != LTV_RADIO_OK) {
        return st;
    }

    uint16_t irq_mask = (uint16_t)(SX126X_IRQ_TX_DONE | SX126X_IRQ_TIMEOUT);
    uint8_t cmd_irq[9] = {
        SX126X_CMD_SET_DIO_IRQ_PARAMS,
        (uint8_t)(irq_mask >> 8), (uint8_t)(irq_mask & 0xFFu),
        (uint8_t)(irq_mask >> 8), (uint8_t)(irq_mask & 0xFFu),
        0u, 0u, 0u, 0u
    };
    st = sx126x_xfer(ctx, cmd_irq, NULL, sizeof(cmd_irq));
    if (st != LTV_RADIO_OK) {
        return st;
    }
    (void)sx126x_clear_irq(ctx, 0xFFFFu);

    /* Enable Heltec V4 external PA path if wired */
    if (ctx->bus.set_fem_mode) {
        ctx->bus.set_fem_mode(ctx->bus.ctx, false, true);
    }

    /* Hardware timeout = timeout_ms * 64 (15.625 us steps) */
    uint32_t hw_timeout = (timeout_ms > 0u) ? (timeout_ms * 64u) : 64000u;
    uint8_t cmd_tx[4] = {
        SX126X_CMD_SET_TX,
        (uint8_t)((hw_timeout >> 16) & 0xFFu),
        (uint8_t)((hw_timeout >> 8) & 0xFFu),
        (uint8_t)(hw_timeout & 0xFFu)
    };
    st = sx126x_xfer(ctx, cmd_tx, NULL, sizeof(cmd_tx));
    if (st != LTV_RADIO_OK) goto tx_failed;

    uint32_t loops = (timeout_ms > 0u ? timeout_ms : 1000u) * 5u;
    for (uint32_t i = 0; i <= loops; ++i) {
        uint16_t irq = 0u;
        st = sx126x_get_irq(ctx, &irq);
        if (st != LTV_RADIO_OK) goto tx_failed;
        if ((irq & SX126X_IRQ_TX_DONE) != 0u) {
            (void)sx126x_clear_irq(ctx, 0xFFFFu);
            if (ctx->bus.set_fem_mode) {
                ctx->bus.set_fem_mode(ctx->bus.ctx, true, false);
            }
            return LTV_RADIO_OK;
        }
        if ((irq & SX126X_IRQ_TIMEOUT) != 0u) {
            (void)sx126x_clear_irq(ctx, 0xFFFFu);
            st = LTV_RADIO_ERR_TIMEOUT;
            goto tx_failed;
        }
        ctx->bus.delay_us(ctx->bus.ctx, 200u);
    }
    st = LTV_RADIO_ERR_TIMEOUT;
tx_failed:
    /* Disable the external front end even if the SPI bus is no longer
     * responding. Best-effort radio standby, without masking root error. */
    if (ctx->bus.set_fem_mode) ctx->bus.set_fem_mode(ctx->bus.ctx, false, false);
    (void)sx126x_xfer(ctx, cmd_stdby, NULL, sizeof(cmd_stdby));
    ctx->in_rx = false;
    return st;
}

static ltv_radio_status_t sx126x_start_rx_impl(ltv_radio_hal_t *radio)
{
    ltv_sx126x_ctx_t *ctx = (ltv_sx126x_ctx_t *)radio->impl;
    if (!ctx->initialized) {
        return LTV_RADIO_ERR_INVALID_ARG;
    }

    if (ctx->bus.set_fem_mode) {
        ctx->bus.set_fem_mode(ctx->bus.ctx, true, false);
    }

    uint8_t cmd_pktp[7] = {
        SX126X_CMD_SET_PACKET_PARAMS,
        (uint8_t)(radio->active_mod.preamble_len >> 8),
        (uint8_t)(radio->active_mod.preamble_len & 0xFFu),
        radio->active_mod.explicit_header ? 0x00u : 0x01u,
        LTV_LORA_MAX_PAYLOAD_BYTES,
        radio->active_mod.crc_enabled ? 0x01u : 0x00u,
        0x00u
    };
    ltv_radio_status_t st = sx126x_xfer(ctx, cmd_pktp, NULL, sizeof(cmd_pktp));
    if (st != LTV_RADIO_OK) {
        return st;
    }

    uint16_t irq_mask = (uint16_t)(SX126X_IRQ_RX_DONE | SX126X_IRQ_CRC_ERR | SX126X_IRQ_HEADER_ERR);
    uint8_t cmd_irq[9] = {
        SX126X_CMD_SET_DIO_IRQ_PARAMS,
        (uint8_t)(irq_mask >> 8), (uint8_t)(irq_mask & 0xFFu),
        (uint8_t)(irq_mask >> 8), (uint8_t)(irq_mask & 0xFFu),
        0u, 0u, 0u, 0u
    };
    st = sx126x_xfer(ctx, cmd_irq, NULL, sizeof(cmd_irq));
    if (st != LTV_RADIO_OK) {
        return st;
    }
    (void)sx126x_clear_irq(ctx, 0xFFFFu);

    /* Continuous RX = 0xFFFFFF */
    uint8_t cmd_rx[4] = {SX126X_CMD_SET_RX, 0xFFu, 0xFFu, 0xFFu};
    st = sx126x_xfer(ctx, cmd_rx, NULL, sizeof(cmd_rx));
    if (st == LTV_RADIO_OK) {
        ctx->in_rx = true;
    }
    return st;
}

static ltv_radio_status_t sx126x_poll_rx_impl(ltv_radio_hal_t *radio, uint8_t *buf,
                                              size_t buf_cap, ltv_rx_result_t *out)
{
    ltv_sx126x_ctx_t *ctx = (ltv_sx126x_ctx_t *)radio->impl;
    if (!ctx->initialized || !out) return LTV_RADIO_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));

    uint16_t irq = 0u;
    ltv_radio_status_t st = sx126x_get_irq(ctx, &irq);
    if (st != LTV_RADIO_OK) return st;
    if (!(irq & (SX126X_IRQ_RX_DONE | SX126X_IRQ_CRC_ERR | SX126X_IRQ_HEADER_ERR)))
        return LTV_RADIO_OK;

    st = sx126x_clear_irq(ctx, irq);
    if (st != LTV_RADIO_OK) return st;
    if (irq & (SX126X_IRQ_CRC_ERR | SX126X_IRQ_HEADER_ERR)) {
        out->crc_error = true;
#if defined(ESP_PLATFORM) && defined(CONFIG_LTV_BENCH_USB_SESSION)
        ESP_LOGW("sx126x", "RX_REJECT irq=0x%04x crc_or_header_error", irq);
#endif
        return LTV_RADIO_ERR_CRC;
    }

    uint8_t tx_bs[4] = {SX126X_CMD_GET_RX_BUFFER_STATUS, 0u, 0u, 0u};
    uint8_t rx_bs[4] = {0};
    st = sx126x_xfer(ctx, tx_bs, rx_bs, sizeof(tx_bs));
    if (st != LTV_RADIO_OK) return st;
    uint8_t pkt_len = rx_bs[2];
    uint8_t start_ptr = rx_bs[3];
    if ((size_t)pkt_len > buf_cap || (pkt_len && !buf)) {
        SX126X_DIAG("RX_BUFFER_SIZE irq=0x%04x len=%u ptr=%u", irq, pkt_len, start_ptr);
        return LTV_RADIO_ERR_INVALID_ARG;
    }
    st = sx126x_read_buffer(ctx, start_ptr, buf, pkt_len);
    if (st != LTV_RADIO_OK) return st;

    uint8_t tx_ps[5] = {SX126X_CMD_GET_PACKET_STATUS, 0u, 0u, 0u, 0u};
    uint8_t rx_ps[5] = {0};
    st = sx126x_xfer(ctx, tx_ps, rx_ps, sizeof(tx_ps));
    if (st != LTV_RADIO_OK) return st;
    out->rssi_dbm = (int16_t)(-((int16_t)rx_ps[2]) / 2);
    out->snr_db = (int8_t)(((int8_t)rx_ps[3]) / 4);
#if defined(ESP_PLATFORM) && defined(CONFIG_LTV_BENCH_USB_SESSION)
    ESP_LOGI("sx126x", "RX_FIFO irq=0x%04x len=%u ptr=%u bs_status=0x%02x pkt_status=0x%02x raw_rssi=%u raw_snr=0x%02x raw_signal_rssi=%u",
             irq, pkt_len, start_ptr, rx_bs[1], rx_ps[1], rx_ps[2], rx_ps[3], rx_ps[4]);
#endif
    out->packet_received = true;
    out->length = pkt_len;
    return LTV_RADIO_OK;
}

static ltv_radio_status_t sx126x_standby_impl(ltv_radio_hal_t *radio)
{
    ltv_sx126x_ctx_t *ctx = (ltv_sx126x_ctx_t *)radio->impl;
    ctx->in_rx = false;
    if (ctx->bus.set_fem_mode) ctx->bus.set_fem_mode(ctx->bus.ctx, false, false);
    uint8_t cmd[2] = {SX126X_CMD_SET_STANDBY, 0x00u};
    return sx126x_xfer(ctx, cmd, NULL, sizeof(cmd));
}

static ltv_radio_status_t sx126x_sleep_impl(ltv_radio_hal_t *radio)
{
    ltv_sx126x_ctx_t *ctx = (ltv_sx126x_ctx_t *)radio->impl;
    ctx->in_rx = false;
    if (ctx->bus.set_fem_mode) {
        ctx->bus.set_fem_mode(ctx->bus.ctx, false, false);
    }
    uint8_t cmd[2] = {SX126X_CMD_SET_SLEEP, 0x04u /* Warm start retain config */};
    return sx126x_xfer(ctx, cmd, NULL, sizeof(cmd));
}

ltv_radio_status_t ltv_sx126x_bind(ltv_radio_hal_t *hal, ltv_sx126x_ctx_t *ctx,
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
    hal->init = sx126x_init_impl;
    hal->configure = sx126x_configure_impl;
    hal->cad_check = sx126x_cad_check_impl;
    hal->transmit = sx126x_transmit_impl;
    hal->start_rx_continuous = sx126x_start_rx_impl;
    hal->poll_rx = sx126x_poll_rx_impl;
    hal->standby = sx126x_standby_impl;
    hal->sleep = sx126x_sleep_impl;
    return LTV_RADIO_OK;
}
