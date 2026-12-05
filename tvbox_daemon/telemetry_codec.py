"""Bit-exact Python codec matching components/telemetry_codec/telemetry_codec.c."""

from __future__ import annotations
from dataclasses import dataclass

EPOCH_2026_UTC = 1767225600
LAT_MIN_DEG = -16.0
LAT_MAX_DEG = 6.0
LON_MIN_DEG = -76.0
LON_MAX_DEG = -44.0
U21_MAX = (1 << 21) - 1

SINGLE_BYTES = 18
DELTA_BYTES = 7
CHUNK_MAGIC = 0xC1
MAX_SAMPLES_PER_CHUNK = 32


@dataclass
class SensorSample:
    origin_id: int
    sequence: int
    timestamp_utc: int
    latitude_deg: float
    longitude_deg: float
    speed_kmh: float
    temperature_c: float
    humidity_pct: float
    co_ppm: float
    co2_ppm: float
    gps_fix_valid: bool = True
    sensor_flags: int = 0


def _clamp(v: int, lo: int, hi: int) -> int:
    return max(lo, min(hi, v))


def _quant_lat(lat: float) -> int:
    norm = _clamp_float((lat - LAT_MIN_DEG) / (LAT_MAX_DEG - LAT_MIN_DEG), 0.0, 1.0)
    return int(round(norm * U21_MAX))


def _dequant_lat(q: int) -> float:
    return LAT_MIN_DEG + (min(q, U21_MAX) / U21_MAX) * (LAT_MAX_DEG - LAT_MIN_DEG)


def _quant_lon(lon: float) -> int:
    norm = _clamp_float((lon - LON_MIN_DEG) / (LON_MAX_DEG - LON_MIN_DEG), 0.0, 1.0)
    return int(round(norm * U21_MAX))


def _dequant_lon(q: int) -> float:
    return LON_MIN_DEG + (min(q, U21_MAX) / U21_MAX) * (LON_MAX_DEG - LON_MIN_DEG)


def _clamp_float(v: float, lo: float, hi: float) -> float:
    return lo if v < lo else (hi if v > hi else v)


def _quant_temp(temp_c: float) -> int:
    return _clamp(int(round((temp_c + 10.0) * 4.0)), 0, 255)


def _dequant_temp(q: int) -> float:
    return (q * 0.25) - 10.0


class _BitWriter:
    def __init__(self) -> None:
        self.acc = 0
        self.nbits = 0

    def write(self, val: int, bits: int) -> None:
        mask = (1 << bits) - 1
        self.acc = (self.acc << bits) | (val & mask)
        self.nbits += bits

    def to_bytes(self) -> bytes:
        assert self.nbits % 8 == 0
        return self.acc.to_bytes(self.nbits // 8, "big")


class _BitReader:
    def __init__(self, data: bytes) -> None:
        self.val = int.from_bytes(data, "big")
        self.rem = len(data) * 8

    def read(self, bits: int) -> int:
        self.rem -= bits
        return (self.val >> self.rem) & ((1 << bits) - 1)

    def read_signed(self, bits: int) -> int:
        u = self.read(bits)
        if u & (1 << (bits - 1)):
            u -= 1 << bits
        return u


def encode_sample(s: SensorSample) -> bytes:
    ts_2s = _clamp((max(0, s.timestamp_utc - EPOCH_2026_UTC)) // 2, 0, 0xFFFFFF)
    bw = _BitWriter()
    bw.write(s.origin_id & 0xFF, 8)
    bw.write(s.sequence & 0xFFFFFF, 24)
    bw.write(ts_2s, 24)
    bw.write(_quant_lat(s.latitude_deg), 21)
    bw.write(_quant_lon(s.longitude_deg), 21)
    bw.write(_clamp(int(round(s.speed_kmh)), 0, 63), 6)
    bw.write(_quant_temp(s.temperature_c), 8)
    bw.write(_clamp(int(round(s.humidity_pct)), 0, 100), 7)
    bw.write(1 if s.gps_fix_valid else 0, 1)
    bw.write(_clamp(int(round(s.co_ppm)), 0, 1023), 10)
    bw.write(_clamp(int(round(s.co2_ppm)), 0, 4095), 12)
    bw.write(s.sensor_flags & 0x03, 2)
    return bw.to_bytes()


def decode_sample(raw: bytes) -> SensorSample:
    if len(raw) < SINGLE_BYTES:
        raise ValueError("Buffer shorter than 18-byte standalone sample")
    br = _BitReader(raw[:SINGLE_BYTES])
    origin_id = br.read(8)
    seq = br.read(24)
    ts_2s = br.read(24)
    lat_q = br.read(21)
    lon_q = br.read(21)
    spd = br.read(6)
    temp_q = br.read(8)
    hum_q = br.read(7)
    gps_ok = bool(br.read(1))
    co_q = br.read(10)
    co2_q = br.read(12)
    flags = br.read(2)
    return SensorSample(
        origin_id=origin_id,
        sequence=seq,
        timestamp_utc=EPOCH_2026_UTC + ts_2s * 2,
        latitude_deg=_dequant_lat(lat_q),
        longitude_deg=_dequant_lon(lon_q),
        speed_kmh=float(spd),
        temperature_c=_dequant_temp(temp_q),
        humidity_pct=float(hum_q),
        co_ppm=float(co_q),
        co2_ppm=float(co2_q),
        gps_fix_valid=gps_ok,
        sensor_flags=flags,
    )


def encode_chunk(samples: list[SensorSample], max_bytes: int = 236) -> tuple[bytes, int]:
    if not samples or max_bytes < (2 + SINGLE_BYTES):
        raise ValueError("Invalid chunk arguments")
    anchor = samples[0]
    out = bytearray([CHUNK_MAGIC, 1]) + encode_sample(anchor)

    prev_ts = _clamp(max(0, anchor.timestamp_utc - EPOCH_2026_UTC) // 2, 0, 0xFFFFFF)
    prev_lat = _quant_lat(anchor.latitude_deg)
    prev_lon = _quant_lon(anchor.longitude_deg)
    prev_temp = _quant_temp(anchor.temperature_c)
    prev_hum = _clamp(int(round(anchor.humidity_pct)), 0, 100)

    count = 1
    for i in range(1, min(len(samples), MAX_SAMPLES_PER_CHUNK)):
        if len(out) + DELTA_BYTES > max_bytes:
            break
        s = samples[i]
        if s.origin_id != anchor.origin_id or s.sequence != anchor.sequence + i:
            break
        cur_ts = _clamp(max(0, s.timestamp_utc - EPOCH_2026_UTC) // 2, 0, 0xFFFFFF)
        dt = cur_ts - prev_ts
        if dt < 0 or dt > 63:
            break
        cur_lat = _quant_lat(s.latitude_deg)
        cur_lon = _quant_lon(s.longitude_deg)
        cur_temp = _quant_temp(s.temperature_c)
        cur_hum = _clamp(int(round(s.humidity_pct)), 0, 100)

        d_lat = cur_lat - prev_lat
        d_lon = cur_lon - prev_lon
        d_temp = cur_temp - prev_temp
        d_hum = cur_hum - prev_hum
        if not (-1024 <= d_lat <= 1023 and -1024 <= d_lon <= 1023 and -8 <= d_temp <= 7 and -16 <= d_hum <= 15):
            break

        bw = _BitWriter()
        bw.write(dt, 6)
        bw.write(d_lat, 11)
        bw.write(d_lon, 11)
        bw.write(d_temp, 4)
        bw.write(d_hum, 5)
        bw.write(_clamp(int(round(s.co_ppm / 2.0)), 0, 511), 9)
        bw.write(_clamp(int(round(s.co2_ppm / 4.0)), 0, 1023), 10)
        out.extend(bw.to_bytes())

        prev_ts, prev_lat, prev_lon, prev_temp, prev_hum = cur_ts, cur_lat, cur_lon, cur_temp, cur_hum
        count += 1

    out[1] = count
    return bytes(out), count


def decode_chunk(buf: bytes) -> list[SensorSample]:
    if len(buf) < 2 + SINGLE_BYTES or buf[0] != CHUNK_MAGIC:
        raise ValueError("Invalid chunk header")
    count = buf[1]
    expected = 2 + SINGLE_BYTES + (count - 1) * DELTA_BYTES
    if count == 0 or len(buf) < expected:
        raise ValueError("Truncated chunk buffer")

    anchor = decode_sample(buf[2 : 2 + SINGLE_BYTES])
    abr = _BitReader(buf[2 : 2 + SINGLE_BYTES])
    _ = abr.read(32)
    cur_ts = abr.read(24)
    cur_lat = abr.read(21)
    cur_lon = abr.read(21)
    _ = abr.read(6)
    cur_temp = abr.read(8)
    cur_hum = abr.read(7)

    results = [anchor]
    pos = 2 + SINGLE_BYTES
    for i in range(1, count):
        dbr = _BitReader(buf[pos : pos + DELTA_BYTES])
        pos += DELTA_BYTES
        cur_ts += dbr.read(6)
        cur_lat = _clamp(cur_lat + dbr.read_signed(11), 0, U21_MAX)
        cur_lon = _clamp(cur_lon + dbr.read_signed(11), 0, U21_MAX)
        cur_temp = _clamp(cur_temp + dbr.read_signed(4), 0, 255)
        cur_hum = _clamp(cur_hum + dbr.read_signed(5), 0, 100)
        co_div2 = dbr.read(9)
        co2_div4 = dbr.read(10)

        results.append(
            SensorSample(
                origin_id=anchor.origin_id,
                sequence=anchor.sequence + i,
                timestamp_utc=EPOCH_2026_UTC + cur_ts * 2,
                latitude_deg=_dequant_lat(cur_lat),
                longitude_deg=_dequant_lon(cur_lon),
                speed_kmh=anchor.speed_kmh,
                temperature_c=_dequant_temp(cur_temp),
                humidity_pct=float(cur_hum),
                co_ppm=float(co_div2 * 2),
                co2_ppm=float(co2_div4 * 4),
                gps_fix_valid=anchor.gps_fix_valid,
                sensor_flags=anchor.sensor_flags,
            )
        )
    return results
