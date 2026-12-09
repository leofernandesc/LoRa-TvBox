#ifndef LTV_DTN_FRAGMENT_V4_H
#define LTV_DTN_FRAGMENT_V4_H
#include "dtn_wire_v4.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Transport-only segmentation. Never store a piece as a DTN fragment. */
#define LTV_V4_PKT_DATA_PIECE 9u
#define LTV_V4_PIECE_META_BYTES 2u
#define LTV_V4_PIECE_DATA_MAX (LTV_DTN_V4_MAX_DATA_PAYLOAD-LTV_V4_PIECE_META_BYTES)

typedef enum { LTV_V4_RECORD_REJECT=0, LTV_V4_RECORD_PARTIAL,
               LTV_V4_RECORD_COMPLETE } ltv_v4_record_result_t;

/* One assembly per logical slot, scoped to a single authenticated session
 * and burst. Reset on session/burst change. Not a persisted record.
 * Treat members as private. No buffer/context aliasing. */
typedef struct {
    uint8_t seen;
    bool split;
    ltv_data_burst_frame_t record;
} ltv_v4_record_rx_t;

void ltv_v4_record_reset(ltv_v4_record_rx_t *rx);
size_t ltv_v4_record_parts(const ltv_data_burst_frame_t *record);
/* Encode part and authenticate it, allocating a fresh counter per send.
 * For split records send parts consecutively with the SAME logical slot.
 * Only the final part carries end_of_burst. */
size_t ltv_v4_record_seal(ltv_auth_session_t *s,const ltv_data_burst_frame_t *record,
                          size_t part,uint8_t *out,size_t cap);
/* Authenticate before assembly. COMPLETE returns the original canonical
 * record, not a piece; ACK only after successful store admission.
 * PARTIAL/REJECT leave output unchanged. Repeat COMPLETE is idempotent.
 * Caller selects the proper slot from authenticated bytes, or uses a single
 * assembly with non-interleaved slots. See accept_body for FSM use. */
ltv_v4_record_result_t ltv_v4_record_open(ltv_auth_session_t *s,ltv_v4_record_rx_t *rx,
    const uint8_t *wire,size_t len,ltv_data_burst_frame_t *out);
/* For bodies already verified by ltv_v4_session_open ONLY. */
ltv_v4_record_result_t ltv_v4_record_accept_body(ltv_v4_record_rx_t *rx,
    const uint8_t *body,size_t len,ltv_data_burst_frame_t *out);
/* Structural validation for the V4 wire envelope. Internal V3-layout
 * version nibble with new type 9; never a valid V3 DATA frame. */
bool ltv_v4_piece_decode(const uint8_t *body,size_t len,
    ltv_data_burst_frame_t *piece,uint8_t *original_len,uint8_t *part);

#ifdef __cplusplus
}
#endif
#endif
