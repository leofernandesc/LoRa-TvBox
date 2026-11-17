#ifndef RA02_TX_STAGE_H
#define RA02_TX_STAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Experimental SPI FIFO staging ONLY; not a transmit driver.
 * The RX FIFO uses base 0x00. Keep this bench TX staging area at 0x80.
 */
#define RA02_TX_STAGE_BASE (0x80u)
#define RA02_TX_STAGE_MIN_BYTES (11u)
#define RA02_TX_STAGE_MAX_BYTES (43u)
#define RA02_TX_STAGE_CHUNK_BYTES (16u)
#define RA02_TX_STAGE_SPI_BYTES (RA02_TX_STAGE_CHUNK_BYTES + 1u)

/* Only RegFifoTxBaseAddr, RegFifoAddrPtr and RegPayloadLength are
 * authorized for a finite, single-frame FIFO test. No PA, TX mode or RF.
 */
bool ra02_tx_stage_config_write_allowed(uint8_t reg, uint8_t value);

/* Write SPI frame: first byte is RegFifo with write bit, then up to 16 bytes.
 * Returns bytes to clock (1 + payload) or 0 on invalid arguments.
 */
size_t ra02_tx_stage_write_burst(const uint8_t *frame, size_t frame_size,
                                 size_t offset, uint8_t out[RA02_TX_STAGE_SPI_BYTES]);

#endif
