#include "dtn_queue_snapshot.h"

#include <string.h>

#define SNAPSHOT_HEADER_SIZE 14u
#define SNAPSHOT_ENTRY_FIXED_SIZE 10u
#define SNAPSHOT_CRC_SIZE 4u
#define SNAPSHOT_FLAG_SEQUENCE_EXHAUSTED 0x01u

static const uint8_t SNAPSHOT_MAGIC[4] = {'L', 'T', 'V', 'Q'};

static void put_u16_le(uint8_t *dst, uint16_t value)
{
    dst[0] = (uint8_t)value;
    dst[1] = (uint8_t)(value >> 8);
}

static void put_u32_le(uint8_t *dst, uint32_t value)
{
    dst[0] = (uint8_t)value;
    dst[1] = (uint8_t)(value >> 8);
    dst[2] = (uint8_t)(value >> 16);
    dst[3] = (uint8_t)(value >> 24);
}

static uint16_t get_u16_le(const uint8_t *src)
{
    return (uint16_t)((uint16_t)src[0] | ((uint16_t)src[1] << 8));
}

static uint32_t get_u32_le(const uint8_t *src)
{
    return (uint32_t)src[0] | ((uint32_t)src[1] << 8) |
           ((uint32_t)src[2] << 16) | ((uint32_t)src[3] << 24);
}

static uint32_t crc32_ieee(const uint8_t *bytes, size_t length)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0u; i < length; ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0u; bit < 8u; ++bit) {
            const uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xedb88320u & mask);
        }
    }
    return ~crc;
}

static bool valid_state(uint8_t state, uint8_t version)
{
    if (version == LTV_DTN_QUEUE_SNAPSHOT_LEGACY_VERSION) {
        return state <= (uint8_t)LTV_DTN_MESSAGE_FAILED;
    }
    return state <= (uint8_t)LTV_DTN_MESSAGE_STORED_DURABLE;
}

static bool valid_queue(const ltv_dtn_queue_t *queue, uint8_t version)
{
    if (queue == NULL || !queue->initialized || queue->local_origin_id == 0u ||
        queue->capacity == 0u || queue->capacity > LTV_DTN_QUEUE_MAX_CAPACITY ||
        queue->count > queue->capacity || queue->next_sequence == 0u ||
        (queue->sequence_exhausted && queue->next_sequence != UINT32_MAX)) {
        return false;
    }
    for (size_t i = 0u; i < queue->count; ++i) {
        const ltv_dtn_message_t *message = &queue->entries[i];
        if (message->id.origin_id == 0u || message->id.sequence == 0u ||
            message->destination_id == 0u ||
            message->content_len == 0u ||
            message->content_len > LTV_LINK_DATA_CONTENT_MAX ||
            !valid_state((uint8_t)message->state, version)) {
            return false;
        }
        if (version == LTV_DTN_QUEUE_SNAPSHOT_LEGACY_VERSION) {
            if (message->id.origin_id != queue->local_origin_id ||
                message->destination_id == queue->local_origin_id ||
                (!queue->sequence_exhausted &&
                 message->id.sequence >= queue->next_sequence)) {
                return false;
            }
        } else if (message->id.origin_id == queue->local_origin_id) {
            if (message->destination_id == queue->local_origin_id ||
                (message->state != LTV_DTN_MESSAGE_PENDING &&
                 message->state != LTV_DTN_MESSAGE_IN_FLIGHT &&
                 message->state != LTV_DTN_MESSAGE_ACKED_VOLATILE &&
                 message->state != LTV_DTN_MESSAGE_FAILED &&
                 message->state != LTV_DTN_MESSAGE_ACKED_DURABLE) ||
                (!queue->sequence_exhausted &&
                 message->id.sequence >= queue->next_sequence)) {
                return false;
            }
        } else if (message->destination_id != queue->local_origin_id ||
                   message->state != LTV_DTN_MESSAGE_STORED_DURABLE) {
            return false;
        }
        for (size_t j = 0u; j < i; ++j) {
            if (ltv_dtn_message_id_equal(message->id, queue->entries[j].id)) {
                return false;
            }
        }
    }
    return true;
}

ltv_dtn_snapshot_result_t ltv_dtn_queue_snapshot_encode(
    const ltv_dtn_queue_t *queue, uint8_t *buffer, size_t capacity,
    size_t *length)
{
    if (length != NULL) *length = 0u;
    if (!valid_queue(queue, LTV_DTN_QUEUE_SNAPSHOT_VERSION) ||
        buffer == NULL || length == NULL ||
        capacity < SNAPSHOT_HEADER_SIZE + SNAPSHOT_CRC_SIZE) {
        return LTV_DTN_SNAPSHOT_INVALID;
    }

    size_t pos = 0u;
    memcpy(&buffer[pos], SNAPSHOT_MAGIC, sizeof(SNAPSHOT_MAGIC));
    pos += sizeof(SNAPSHOT_MAGIC);
    buffer[pos++] = LTV_DTN_QUEUE_SNAPSHOT_VERSION;
    buffer[pos++] = (uint8_t)queue->capacity;
    buffer[pos++] = (uint8_t)queue->count;
    buffer[pos++] = queue->sequence_exhausted ?
                    SNAPSHOT_FLAG_SEQUENCE_EXHAUSTED : 0u;
    put_u16_le(&buffer[pos], queue->local_origin_id);
    pos += 2u;
    put_u32_le(&buffer[pos], queue->next_sequence);
    pos += 4u;

    for (size_t i = 0u; i < queue->count; ++i) {
        const ltv_dtn_message_t *message = &queue->entries[i];
        const size_t required = SNAPSHOT_ENTRY_FIXED_SIZE +
                                message->content_len + SNAPSHOT_CRC_SIZE;
        if (pos > capacity || required > capacity - pos) {
            return LTV_DTN_SNAPSHOT_INVALID;
        }
        put_u16_le(&buffer[pos], message->id.origin_id);
        pos += 2u;
        put_u32_le(&buffer[pos], message->id.sequence);
        pos += 4u;
        put_u16_le(&buffer[pos], message->destination_id);
        pos += 2u;
        buffer[pos++] = (uint8_t)message->state;
        buffer[pos++] = message->content_len;
        memcpy(&buffer[pos], message->content, message->content_len);
        pos += message->content_len;
    }

    if (pos > capacity || SNAPSHOT_CRC_SIZE > capacity - pos) {
        return LTV_DTN_SNAPSHOT_INVALID;
    }
    put_u32_le(&buffer[pos], crc32_ieee(buffer, pos));
    pos += SNAPSHOT_CRC_SIZE;
    *length = pos;
    return LTV_DTN_SNAPSHOT_OK;
}

ltv_dtn_snapshot_result_t ltv_dtn_queue_snapshot_decode(
    const uint8_t *buffer, size_t length, uint16_t expected_origin_id,
    size_t expected_capacity, ltv_dtn_queue_t *queue)
{
    if (buffer == NULL || queue == NULL || expected_origin_id == 0u ||
        expected_capacity == 0u ||
        expected_capacity > LTV_DTN_QUEUE_MAX_CAPACITY ||
        length < SNAPSHOT_HEADER_SIZE + SNAPSHOT_CRC_SIZE ||
        length > LTV_DTN_QUEUE_SNAPSHOT_MAX_SIZE) {
        return LTV_DTN_SNAPSHOT_INVALID;
    }
    if (memcmp(buffer, SNAPSHOT_MAGIC, sizeof(SNAPSHOT_MAGIC)) != 0) {
        return LTV_DTN_SNAPSHOT_INVALID;
    }
    const uint8_t version = buffer[4];
    if (version != LTV_DTN_QUEUE_SNAPSHOT_LEGACY_VERSION &&
        version != LTV_DTN_QUEUE_SNAPSHOT_VERSION) {
        return LTV_DTN_SNAPSHOT_UNSUPPORTED_VERSION;
    }

    const size_t stored_capacity = buffer[5];
    const size_t count = buffer[6];
    const uint8_t flags = buffer[7];
    const uint16_t origin_id = get_u16_le(&buffer[8]);
    const uint32_t next_sequence = get_u32_le(&buffer[10]);
    const bool sequence_exhausted =
        (flags & SNAPSHOT_FLAG_SEQUENCE_EXHAUSTED) != 0u;
    if ((flags & (uint8_t)~SNAPSHOT_FLAG_SEQUENCE_EXHAUSTED) != 0u ||
        stored_capacity != expected_capacity || count > stored_capacity ||
        origin_id != expected_origin_id || next_sequence == 0u ||
        (sequence_exhausted && next_sequence != UINT32_MAX)) {
        return LTV_DTN_SNAPSHOT_INVALID;
    }

    const size_t crc_pos = length - SNAPSHOT_CRC_SIZE;
    if (get_u32_le(&buffer[crc_pos]) != crc32_ieee(buffer, crc_pos)) {
        return LTV_DTN_SNAPSHOT_BAD_CRC;
    }

    ltv_dtn_queue_t decoded = {0};
    if (ltv_dtn_queue_init(&decoded, origin_id, stored_capacity) !=
        LTV_DTN_QUEUE_OK) {
        return LTV_DTN_SNAPSHOT_INVALID;
    }
    decoded.next_sequence = next_sequence;
    decoded.sequence_exhausted = sequence_exhausted;
    decoded.count = count;

    size_t pos = SNAPSHOT_HEADER_SIZE;
    for (size_t i = 0u; i < count; ++i) {
        if (pos > crc_pos || SNAPSHOT_ENTRY_FIXED_SIZE > crc_pos - pos) {
            return LTV_DTN_SNAPSHOT_INVALID;
        }
        ltv_dtn_message_t *message = &decoded.entries[i];
        message->id.origin_id = get_u16_le(&buffer[pos]);
        pos += 2u;
        message->id.sequence = get_u32_le(&buffer[pos]);
        pos += 4u;
        message->destination_id = get_u16_le(&buffer[pos]);
        pos += 2u;
        const uint8_t state = buffer[pos++];
        message->content_len = buffer[pos++];
        if (!valid_state(state, version) || message->content_len == 0u ||
            message->content_len > LTV_LINK_DATA_CONTENT_MAX ||
            pos > crc_pos || message->content_len > crc_pos - pos) {
            return LTV_DTN_SNAPSHOT_INVALID;
        }
        message->state = (ltv_dtn_message_state_t)state;
        memcpy(message->content, &buffer[pos], message->content_len);
        pos += message->content_len;
    }
    if (pos != crc_pos || !valid_queue(&decoded, version)) {
        return LTV_DTN_SNAPSHOT_INVALID;
    }
    *queue = decoded;
    return LTV_DTN_SNAPSHOT_OK;
}

const char *ltv_dtn_snapshot_result_name(ltv_dtn_snapshot_result_t result)
{
    switch (result) {
    case LTV_DTN_SNAPSHOT_OK: return "OK";
    case LTV_DTN_SNAPSHOT_INVALID: return "INVALID";
    case LTV_DTN_SNAPSHOT_UNSUPPORTED_VERSION: return "UNSUPPORTED_VERSION";
    case LTV_DTN_SNAPSHOT_BAD_CRC: return "BAD_CRC";
    default: return "UNKNOWN";
    }
}
