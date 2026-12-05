#include "telemetry_codec.h"
#include <math.h>
#include <string.h>

#define U21_MAX_VAL 2097151u /* (1 << 21) - 1 */

static uint32_t clamp_u32(int64_t v, uint32_t lo, uint32_t hi)
{
    if (v < (int64_t)lo) {
        return lo;
    }
    if (v > (int64_t)hi) {
        return hi;
    }
    return (uint32_t)v;
}

static uint32_t quantize_lat(double lat_deg)
{
    double norm = (lat_deg - LTV_LAT_MIN_DEG) / (LTV_LAT_MAX_DEG - LTV_LAT_MIN_DEG);
    if (norm < 0.0) norm = 0.0;
    if (norm > 1.0) norm = 1.0;
    return (uint32_t)llround(norm * (double)U21_MAX_VAL);
}

static double dequantize_lat(uint32_t q)
{
    if (q > U21_MAX_VAL) q = U21_MAX_VAL;
    return LTV_LAT_MIN_DEG + ((double)q / (double)U21_MAX_VAL) * (LTV_LAT_MAX_DEG - LTV_LAT_MIN_DEG);
}

static uint32_t quantize_lon(double lon_deg)
{
    double norm = (lon_deg - LTV_LON_MIN_DEG) / (LTV_LON_MAX_DEG - LTV_LON_MIN_DEG);
    if (norm < 0.0) norm = 0.0;
    if (norm > 1.0) norm = 1.0;
    return (uint32_t)llround(norm * (double)U21_MAX_VAL);
}

static double dequantize_lon(uint32_t q)
{
    if (q > U21_MAX_VAL) q = U21_MAX_VAL;
    return LTV_LON_MIN_DEG + ((double)q / (double)U21_MAX_VAL) * (LTV_LON_MAX_DEG - LTV_LON_MIN_DEG);
}

static uint8_t quantize_temp(float temp_c)
{
    int64_t q = llroundf((temp_c + 10.0f) * 4.0f);
    return (uint8_t)clamp_u32(q, 0u, 255u);
}

static float dequantize_temp(uint8_t q)
{
    return ((float)q * 0.25f) - 10.0f;
}

/* Pack bits MSB-first into byte buffer */
static void write_bits(uint8_t *buf, size_t *bit_pos, uint32_t val, uint8_t nbits)
{
    for (int i = (int)nbits - 1; i >= 0; --i) {
        uint8_t bit = (uint8_t)((val >> i) & 1u);
        size_t byte_idx = (*bit_pos) >> 3;
        uint8_t bit_idx = (uint8_t)(7u - ((*bit_pos) & 7u));
        if (bit) {
            buf[byte_idx] |= (uint8_t)(1u << bit_idx);
        } else {
            buf[byte_idx] &= (uint8_t)~(1u << bit_idx);
        }
        (*bit_pos)++;
    }
}

static uint32_t read_bits(const uint8_t *buf, size_t *bit_pos, uint8_t nbits)
{
    uint32_t val = 0u;
    for (uint8_t i = 0u; i < nbits; ++i) {
        size_t byte_idx = (*bit_pos) >> 3;
        uint8_t bit_idx = (uint8_t)(7u - ((*bit_pos) & 7u));
        uint8_t bit = (uint8_t)((buf[byte_idx] >> bit_idx) & 1u);
        val = (val << 1) | bit;
        (*bit_pos)++;
    }
    return val;
}

static int32_t sign_extend(uint32_t val, uint8_t nbits)
{
    uint32_t sign_bit = 1u << (nbits - 1u);
    if ((val & sign_bit) != 0u) {
        uint32_t mask = ~((1u << nbits) - 1u);
        return (int32_t)(val | mask);
    }
    return (int32_t)val;
}

bool ltv_telemetry_encode_sample(const ltv_sensor_sample_t *sample,
                                 uint8_t out[LTV_TELEMETRY_SINGLE_BYTES])
{
    if (!sample || !out) {
        return false;
    }
    memset(out, 0, LTV_TELEMETRY_SINGLE_BYTES);

    uint32_t ts_2s = 0u;
    if (sample->timestamp_utc > LTV_TELEMETRY_EPOCH_2026_UTC) {
        ts_2s = (sample->timestamp_utc - LTV_TELEMETRY_EPOCH_2026_UTC) / 2u;
        if (ts_2s > 0xFFFFFFu) {
            ts_2s = 0xFFFFFFu;
        }
    }

    uint32_t lat_q = quantize_lat(sample->latitude_deg);
    uint32_t lon_q = quantize_lon(sample->longitude_deg);
    uint32_t spd_q = clamp_u32(llroundf(sample->speed_kmh), 0u, 63u);
    uint8_t temp_q = quantize_temp(sample->temperature_c);
    uint32_t hum_q = clamp_u32(llroundf(sample->humidity_pct), 0u, 100u);
    uint32_t co_q = clamp_u32(llroundf(sample->co_ppm), 0u, 1023u);
    uint32_t co2_q = clamp_u32(llroundf(sample->co2_ppm), 0u, 4095u);

    /* Total = 8 + 24 + 24 + 21 + 21 + 6 + 8 + 7 + 1 + 10 + 12 + 2 = 144 bits (18 bytes) */
    size_t bp = 0u;
    write_bits(out, &bp, sample->origin_id, 8u);
    write_bits(out, &bp, sample->sequence & 0xFFFFFFu, 24u);
    write_bits(out, &bp, ts_2s, 24u);
    write_bits(out, &bp, lat_q, 21u);
    write_bits(out, &bp, lon_q, 21u);
    write_bits(out, &bp, spd_q, 6u);
    write_bits(out, &bp, temp_q, 8u);
    write_bits(out, &bp, hum_q, 7u);
    write_bits(out, &bp, sample->gps_fix_valid ? 1u : 0u, 1u);
    write_bits(out, &bp, co_q, 10u);
    write_bits(out, &bp, co2_q, 12u);
    write_bits(out, &bp, sample->sensor_flags & 0x03u, 2u);
    return (bp == 144u);
}

bool ltv_telemetry_decode_sample(const uint8_t in[LTV_TELEMETRY_SINGLE_BYTES],
                                 ltv_sensor_sample_t *out)
{
    if (!in || !out) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    size_t bp = 0u;
    out->origin_id = (uint8_t)read_bits(in, &bp, 8u);
    out->sequence = read_bits(in, &bp, 24u);
    uint32_t ts_2s = read_bits(in, &bp, 24u);
    uint32_t lat_q = read_bits(in, &bp, 21u);
    uint32_t lon_q = read_bits(in, &bp, 21u);
    uint32_t spd_q = read_bits(in, &bp, 6u);
    uint8_t temp_q = (uint8_t)read_bits(in, &bp, 8u);
    uint32_t hum_q = read_bits(in, &bp, 7u);
    uint32_t gps_ok = read_bits(in, &bp, 1u);
    uint32_t co_q = read_bits(in, &bp, 10u);
    uint32_t co2_q = read_bits(in, &bp, 12u);
    uint32_t flags = read_bits(in, &bp, 2u);

    out->timestamp_utc = LTV_TELEMETRY_EPOCH_2026_UTC + ts_2s * 2u;
    out->latitude_deg = dequantize_lat(lat_q);
    out->longitude_deg = dequantize_lon(lon_q);
    out->speed_kmh = (float)spd_q;
    out->temperature_c = dequantize_temp(temp_q);
    out->humidity_pct = (float)hum_q;
    out->gps_fix_valid = (gps_ok != 0u);
    out->co_ppm = (float)co_q;
    out->co2_ppm = (float)co2_q;
    out->sensor_flags = (uint8_t)flags;
    return true;
}

bool ltv_telemetry_chunk_encode(const ltv_sensor_sample_t *samples,
                                size_t sample_count,
                                uint8_t *out_buf,
                                size_t max_out_bytes,
                                size_t *bytes_written,
                                size_t *samples_encoded)
{
    if (!samples || sample_count == 0u || !out_buf ||
        max_out_bytes < (2u + LTV_TELEMETRY_SINGLE_BYTES) ||
        !bytes_written || !samples_encoded) {
        return false;
    }

    out_buf[0] = LTV_TELEMETRY_CHUNK_MAGIC;
    out_buf[1] = 1u; /* Updated once delta loop finishes */
    if (!ltv_telemetry_encode_sample(&samples[0], &out_buf[2])) {
        return false;
    }

    /* Decode back quantized anchor state so deltas accumulate with zero drift! */
    uint32_t prev_ts_2s = (samples[0].timestamp_utc > LTV_TELEMETRY_EPOCH_2026_UTC)
                              ? ((samples[0].timestamp_utc - LTV_TELEMETRY_EPOCH_2026_UTC) / 2u)
                              : 0u;
    int32_t prev_lat_q = (int32_t)quantize_lat(samples[0].latitude_deg);
    int32_t prev_lon_q = (int32_t)quantize_lon(samples[0].longitude_deg);
    int32_t prev_temp_q = (int32_t)quantize_temp(samples[0].temperature_c);
    int32_t prev_hum_q = (int32_t)clamp_u32(llroundf(samples[0].humidity_pct), 0u, 100u);

    size_t pos = 2u + LTV_TELEMETRY_SINGLE_BYTES;
    size_t count = 1u;

    for (size_t i = 1u; i < sample_count && count < LTV_TELEMETRY_MAX_SAMPLES_PER_CHUNK; ++i) {
        if (pos + LTV_TELEMETRY_DELTA_BYTES > max_out_bytes) {
            break;
        }
        if (samples[i].origin_id != samples[0].origin_id ||
            samples[i].sequence != (samples[0].sequence + (uint32_t)i)) {
            break;
        }

        uint32_t cur_ts_2s = (samples[i].timestamp_utc > LTV_TELEMETRY_EPOCH_2026_UTC)
                                 ? ((samples[i].timestamp_utc - LTV_TELEMETRY_EPOCH_2026_UTC) / 2u)
                                 : 0u;
        if (cur_ts_2s < prev_ts_2s || (cur_ts_2s - prev_ts_2s) > 63u) {
            break;
        }
        int32_t cur_lat_q = (int32_t)quantize_lat(samples[i].latitude_deg);
        int32_t cur_lon_q = (int32_t)quantize_lon(samples[i].longitude_deg);
        int32_t cur_temp_q = (int32_t)quantize_temp(samples[i].temperature_c);
        int32_t cur_hum_q = (int32_t)clamp_u32(llroundf(samples[i].humidity_pct), 0u, 100u);

        int32_t d_lat = cur_lat_q - prev_lat_q;
        int32_t d_lon = cur_lon_q - prev_lon_q;
        int32_t d_temp = cur_temp_q - prev_temp_q;
        int32_t d_hum = cur_hum_q - prev_hum_q;

        if (d_lat < -1024 || d_lat > 1023 ||
            d_lon < -1024 || d_lon > 1023 ||
            d_temp < -8 || d_temp > 7 ||
            d_hum < -16 || d_hum > 15) {
            break;
        }

        uint32_t co_div2 = clamp_u32(llroundf(samples[i].co_ppm / 2.0f), 0u, 511u);
        uint32_t co2_div4 = clamp_u32(llroundf(samples[i].co2_ppm / 4.0f), 0u, 1023u);

        /* 6 + 11 + 11 + 4 + 5 + 9 + 10 = 56 bits (7 bytes) */
        uint8_t delta_bytes[LTV_TELEMETRY_DELTA_BYTES] = {0};
        size_t bp = 0u;
        write_bits(delta_bytes, &bp, cur_ts_2s - prev_ts_2s, 6u);
        write_bits(delta_bytes, &bp, (uint32_t)d_lat & 0x7FFu, 11u);
        write_bits(delta_bytes, &bp, (uint32_t)d_lon & 0x7FFu, 11u);
        write_bits(delta_bytes, &bp, (uint32_t)d_temp & 0x0Fu, 4u);
        write_bits(delta_bytes, &bp, (uint32_t)d_hum & 0x1Fu, 5u);
        write_bits(delta_bytes, &bp, co_div2, 9u);
        write_bits(delta_bytes, &bp, co2_div4, 10u);

        memcpy(&out_buf[pos], delta_bytes, LTV_TELEMETRY_DELTA_BYTES);
        pos += LTV_TELEMETRY_DELTA_BYTES;
        count++;

        prev_ts_2s = cur_ts_2s;
        prev_lat_q = cur_lat_q;
        prev_lon_q = cur_lon_q;
        prev_temp_q = cur_temp_q;
        prev_hum_q = cur_hum_q;
    }

    out_buf[1] = (uint8_t)count;
    *bytes_written = pos;
    *samples_encoded = count;
    return true;
}

bool ltv_telemetry_chunk_decode(const uint8_t *in_buf,
                                size_t in_len,
                                ltv_sensor_sample_t *out_samples,
                                size_t max_samples,
                                size_t *samples_decoded)
{
    if (!in_buf || in_len < (2u + LTV_TELEMETRY_SINGLE_BYTES) ||
        !out_samples || max_samples == 0u || !samples_decoded) {
        return false;
    }
    if (in_buf[0] != LTV_TELEMETRY_CHUNK_MAGIC) {
        return false;
    }
    size_t count = in_buf[1];
    if (count == 0u || count > LTV_TELEMETRY_MAX_SAMPLES_PER_CHUNK || count > max_samples) {
        return false;
    }
    size_t expected_len = 2u + LTV_TELEMETRY_SINGLE_BYTES + (count - 1u) * LTV_TELEMETRY_DELTA_BYTES;
    if (in_len < expected_len) {
        return false;
    }

    if (!ltv_telemetry_decode_sample(&in_buf[2], &out_samples[0])) {
        return false;
    }

    /* Reconstruct exact quantized anchor integers from wire bits */
    size_t abp = 32u; /* Skip origin_id (8) + seq (24) */
    uint32_t cur_ts_2s = read_bits(&in_buf[2], &abp, 24u);
    int32_t cur_lat_q = (int32_t)read_bits(&in_buf[2], &abp, 21u);
    int32_t cur_lon_q = (int32_t)read_bits(&in_buf[2], &abp, 21u);
    (void)read_bits(&in_buf[2], &abp, 6u); /* speed */
    int32_t cur_temp_q = (int32_t)read_bits(&in_buf[2], &abp, 8u);
    int32_t cur_hum_q = (int32_t)read_bits(&in_buf[2], &abp, 7u);

    size_t pos = 2u + LTV_TELEMETRY_SINGLE_BYTES;
    for (size_t i = 1u; i < count; ++i) {
        size_t bp = 0u;
        uint32_t dt = read_bits(&in_buf[pos], &bp, 6u);
        int32_t d_lat = sign_extend(read_bits(&in_buf[pos], &bp, 11u), 11u);
        int32_t d_lon = sign_extend(read_bits(&in_buf[pos], &bp, 11u), 11u);
        int32_t d_temp = sign_extend(read_bits(&in_buf[pos], &bp, 4u), 4u);
        int32_t d_hum = sign_extend(read_bits(&in_buf[pos], &bp, 5u), 5u);
        uint32_t co_div2 = read_bits(&in_buf[pos], &bp, 9u);
        uint32_t co2_div4 = read_bits(&in_buf[pos], &bp, 10u);
        pos += LTV_TELEMETRY_DELTA_BYTES;

        cur_ts_2s += dt;
        cur_lat_q = (int32_t)clamp_u32(cur_lat_q + d_lat, 0u, U21_MAX_VAL);
        cur_lon_q = (int32_t)clamp_u32(cur_lon_q + d_lon, 0u, U21_MAX_VAL);
        cur_temp_q = (int32_t)clamp_u32(cur_temp_q + d_temp, 0u, 255u);
        cur_hum_q = (int32_t)clamp_u32(cur_hum_q + d_hum, 0u, 100u);

        ltv_sensor_sample_t *dst = &out_samples[i];
        *dst = out_samples[0];
        dst->sequence = out_samples[0].sequence + (uint32_t)i;
        dst->timestamp_utc = LTV_TELEMETRY_EPOCH_2026_UTC + cur_ts_2s * 2u;
        dst->latitude_deg = dequantize_lat((uint32_t)cur_lat_q);
        dst->longitude_deg = dequantize_lon((uint32_t)cur_lon_q);
        dst->temperature_c = dequantize_temp((uint8_t)cur_temp_q);
        dst->humidity_pct = (float)cur_hum_q;
        dst->co_ppm = (float)(co_div2 * 2u);
        dst->co2_ppm = (float)(co2_div4 * 4u);
    }

    *samples_decoded = count;
    return true;
}
