"""Byte-exact COBS + CRC16-CCITT framing matching components/tvbox_bridge/tvbox_bridge.c."""

from __future__ import annotations

MSG_PING = 0x01
MSG_PONG = 0x02
MSG_PUSH_TX_ITEM = 0x10
MSG_RX_INGEST_ITEM = 0x11
MSG_STORAGE_ACK = 0x12
MSG_SACK_REPORT = 0x13
MSG_RADIO_TELEMETRY = 0x20


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def cobs_encode(data: bytes) -> bytes:
    out = bytearray([0])
    code_idx = 0
    code = 1
    for b in data:
        if b == 0:
            out[code_idx] = code
            code = 1
            code_idx = len(out)
            out.append(0)
        else:
            out.append(b)
            code += 1
            if code == 0xFF:
                out[code_idx] = code
                code = 1
                code_idx = len(out)
                out.append(0)
    out[code_idx] = code
    return bytes(out)


def cobs_decode(data: bytes) -> bytes:
    if not data:
        raise ValueError("Empty COBS buffer")
    out = bytearray()
    idx = 0
    n = len(data)
    while idx < n:
        code = data[idx]
        if code == 0 or (idx + code > n and code != 1):
            raise ValueError("Invalid COBS code byte")
        idx += 1
        out.extend(data[idx : idx + code - 1])
        idx += code - 1
        if code != 0xFF and idx < n:
            out.append(0)
    return bytes(out)


def pack_tvb_frame(msg_type: int, seq: int, body: bytes = b"") -> bytes:
    if len(body) > 300:
        raise ValueError("Body exceeds 300-byte TVB frame limit")
    header_and_body = bytes([msg_type & 0xFF, seq & 0xFF]) + body
    crc = crc16_ccitt(header_and_body)
    raw = header_and_body + bytes([(crc >> 8) & 0xFF, crc & 0xFF])
    return cobs_encode(raw) + b"\x00"


def unpack_tvb_frame(wire: bytes) -> tuple[int, int, bytes]:
    if wire.endswith(b"\x00"):
        wire = wire[:-1]
    raw = cobs_decode(wire)
    if len(raw) < 4:
        raise ValueError("Frame too short")
    rx_crc = (raw[-2] << 8) | raw[-1]
    calc_crc = crc16_ccitt(raw[:-2])
    if rx_crc != calc_crc:
        raise ValueError(f"CRC mismatch: got 0x{rx_crc:04X}, expected 0x{calc_crc:04X}")
    return raw[0], raw[1], raw[2:-2]
