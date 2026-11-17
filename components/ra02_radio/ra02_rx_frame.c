#include "ra02_rx_frame.h"

ra02_rx_kind_t ra02_rx_classify(uint8_t irq, uint8_t payload_length,
                                size_t buffer_capacity, bool crc_present)
{
    if ((irq & RA02_RX_IRQ_CRC_ERROR) != 0u) return RA02_RX_CRC_ERROR;
    if ((irq & RA02_RX_IRQ_DONE) != 0u) {
        if (!crc_present) return RA02_RX_CRC_ERROR;
        if (payload_length == 0u || payload_length > RA02_RX_FRAME_MAX ||
            payload_length > buffer_capacity) return RA02_RX_BAD_LENGTH;
        return RA02_RX_FRAME;
    }
    if ((irq & RA02_RX_IRQ_TIMEOUT) != 0u) return RA02_RX_TIMEOUT;
    return RA02_RX_NO_EVENT;
}

int16_t ra02_rx_snr_q4(uint8_t raw_snr)
{
    return raw_snr < 128u ? (int16_t)raw_snr : (int16_t)raw_snr - 256;
}

int16_t ra02_rx_rssi_q4(uint8_t raw_pkt_rssi, uint8_t raw_snr)
{
    const int16_t snr = ra02_rx_snr_q4(raw_snr);
    const int16_t rssi = ((int16_t)raw_pkt_rssi - 164) * 4;
    return rssi + (snr < 0 ? snr : 0);
}
