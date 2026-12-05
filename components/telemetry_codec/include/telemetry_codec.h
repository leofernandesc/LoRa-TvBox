#ifndef LTV_TELEMETRY_CODEC_H
#define LTV_TELEMETRY_CODEC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Custom epoch: 2026-01-01T00:00:00Z */
#define LTV_TELEMETRY_EPOCH_2026_UTC 1767225600u

/* Amazon / Regional Bounding Box for 21-bit fixed-point (~1.16 m lat, ~1.69 m lon precision) */
#define LTV_LAT_MIN_DEG (-16.0)
#define LTV_LAT_MAX_DEG (6.0)
#define LTV_LON_MIN_DEG (-76.0)
#define LTV_LON_MAX_DEG (-44.0)

#define LTV_TELEMETRY_SINGLE_BYTES 18u
#define LTV_TELEMETRY_DELTA_BYTES  7u
#define LTV_TELEMETRY_CHUNK_MAGIC  0xC1u
#define LTV_TELEMETRY_MAX_SAMPLES_PER_CHUNK 32u

/* Sensor flags (2 bits) */
#define LTV_SENSOR_FLAG_MQ_WARMUP  0x01u
#define LTV_SENSOR_FLAG_GAS_ALERT  0x02u

/* Complete environmental + GPS reading matching the prototype PDF sensors:
 * GPS (TinyGPS++), DHT11 (Temp + Humidity), MQ-7 (CO), MQ-135 (CO2/Air quality). */
typedef struct {
    uint8_t origin_id;       /* 1..254 boat ID */
    uint32_t sequence;       /* 24-bit monotonic record counter (0..16777215) */
    uint32_t timestamp_utc;  /* Unix UTC seconds */
    double latitude_deg;     /* WGS84 degrees */
    double longitude_deg;    /* WGS84 degrees */
    float speed_kmh;         /* 0..63 km/h */
    float temperature_c;     /* DHT11/BME280: -10.0 .. +53.75 C */
    float humidity_pct;      /* DHT11: 0 .. 100 % RH */
    float co_ppm;            /* MQ-7: 0 .. 1023 ppm */
    float co2_ppm;           /* MQ-135: 0 .. 4095 ppm */
    bool gps_fix_valid;      /* True if UTC/coords come from valid GPS fix */
    uint8_t sensor_flags;    /* 2-bit status/alert flags */
} ltv_sensor_sample_t;

/* Encode/decode a standalone truncated 18-byte binary record (~86% smaller than JSON) */
bool ltv_telemetry_encode_sample(const ltv_sensor_sample_t *sample,
                                 uint8_t out[LTV_TELEMETRY_SINGLE_BYTES]);

bool ltv_telemetry_decode_sample(const uint8_t in[LTV_TELEMETRY_SINGLE_BYTES],
                                 ltv_sensor_sample_t *out);

/* Pack a contiguous time-series of samples from the same origin into a single
 * LoRa burst payload (up to max_out_bytes, e.g. 236 bytes -> up to 31 samples!).
 * Stops cleanly if buffer fills or a sample exceeds delta bounds. */
bool ltv_telemetry_chunk_encode(const ltv_sensor_sample_t *samples,
                                size_t sample_count,
                                uint8_t *out_buf,
                                size_t max_out_bytes,
                                size_t *bytes_written,
                                size_t *samples_encoded);

bool ltv_telemetry_chunk_decode(const uint8_t *in_buf,
                                size_t in_len,
                                ltv_sensor_sample_t *out_samples,
                                size_t max_samples,
                                size_t *samples_decoded);

#ifdef __cplusplus
}
#endif

#endif /* LTV_TELEMETRY_CODEC_H */
