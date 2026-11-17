#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "ra02_rx_frame.h"

int main(void)
{
    assert(ra02_rx_classify(0, 0, 64, true) == RA02_RX_NO_EVENT);
    assert(ra02_rx_classify(RA02_RX_IRQ_DONE, 15, 64, true) == RA02_RX_FRAME);
    assert(ra02_rx_classify(RA02_RX_IRQ_DONE | RA02_RX_IRQ_CRC_ERROR, 15, 64, true) == RA02_RX_CRC_ERROR);
    assert(ra02_rx_classify(RA02_RX_IRQ_CRC_ERROR, 0, 64, true) == RA02_RX_CRC_ERROR);
    assert(ra02_rx_classify(RA02_RX_IRQ_DONE, 0, 64, true) == RA02_RX_BAD_LENGTH);
    assert(ra02_rx_classify(RA02_RX_IRQ_DONE, 65, 255, true) == RA02_RX_BAD_LENGTH);
    assert(ra02_rx_classify(RA02_RX_IRQ_DONE, 17, 16, true) == RA02_RX_BAD_LENGTH);
    assert(ra02_rx_classify(RA02_RX_IRQ_TIMEOUT, 0, 64, true) == RA02_RX_TIMEOUT);
    assert(ra02_rx_classify(RA02_RX_IRQ_TIMEOUT | RA02_RX_IRQ_DONE, 1, 64, true) == RA02_RX_FRAME);
    assert(ra02_rx_classify(RA02_RX_IRQ_DONE, 15, 64, false) == RA02_RX_CRC_ERROR);
    assert(ra02_rx_snr_q4(0x00u) == 0);
    assert(ra02_rx_snr_q4(0x04u) == 4);
    assert(ra02_rx_snr_q4(0xffu) == -1);
    assert(ra02_rx_snr_q4(0x80u) == -128);
    assert(ra02_rx_rssi_q4(100u, 0) == -256);
    assert(ra02_rx_rssi_q4(100u, 0xfcu) == -260);
    assert(ra02_rx_rssi_q4(255u, 0x7fu) == 364);
    puts("PASS: SX1278 RxDone/CRC/length classification and LF RSSI/SNR math");
    return 0;
}
