#include "ra02_tx_stage.h"

#include <string.h>

bool ra02_tx_stage_config_write_allowed(uint8_t reg, uint8_t value)
{
    if (reg == 0x0eu || reg == 0x0du) {
        return value == RA02_TX_STAGE_BASE;
    }
    if (reg == 0x22u) {
        return value >= RA02_TX_STAGE_MIN_BYTES &&
               value <= RA02_TX_STAGE_MAX_BYTES;
    }
    return false;
}

size_t ra02_tx_stage_write_burst(const uint8_t *frame, size_t frame_size,
                                 size_t offset, uint8_t out[RA02_TX_STAGE_SPI_BYTES])
{
    if (out == NULL || frame == NULL ||
        frame_size < RA02_TX_STAGE_MIN_BYTES ||
        frame_size > RA02_TX_STAGE_MAX_BYTES || offset >= frame_size) {
        return 0u;
    }
    const size_t pending = frame_size - offset;
    const size_t n = pending > RA02_TX_STAGE_CHUNK_BYTES ?
                     RA02_TX_STAGE_CHUNK_BYTES : pending;
    memset(out, 0, RA02_TX_STAGE_SPI_BYTES);
    out[0] = 0x80u; /* RegFifo write, not TX mode */
    memcpy(out + 1u, frame + offset, n);
    return n + 1u;
}
