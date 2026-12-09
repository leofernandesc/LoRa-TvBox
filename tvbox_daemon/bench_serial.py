"""RX-only bench smoke test. Never requests RF transmission or custody."""
from __future__ import annotations
import argparse
import time
from .cobs_bridge import (
    MSG_PING, MSG_PONG, MSG_CACHE_IMPORT, MSG_CACHE_ACK,
    pack_record, pack_tvb_frame, unpack_tvb_frame,
)

def exchange(port, kind, seq, body, expected_kind, expected_body, timeout=2.0):
    wire = pack_tvb_frame(kind, seq, body)
    if port.write(wire) != len(wire):
        raise RuntimeError("Short UART write")
    deadline = time.monotonic() + timeout
    buf = bytearray()
    discard = False
    while time.monotonic() < deadline:
        for b in port.read(256):
            if discard:
                if b == 0:
                    discard = False
                continue
            if len(buf) >= 308:
                buf.clear()
                discard = b != 0
                continue
            buf.append(b)
            if b != 0:
                continue
            try:
                reply = unpack_tvb_frame(bytes(buf))
            except ValueError:
                buf.clear()
                continue
            buf.clear()
            if reply[0] == expected_kind and reply[1] == seq:
                if reply[2] != expected_body:
                    raise RuntimeError(f"Unexpected response body: {reply[2].hex()}")
                return
    raise TimeoutError(f"No matching response to type={kind:#x} seq={seq}")

def run_smoke(port):
    # Reserved bench identity. Only use an isolated, freshly booted RX-only node.
    record = pack_record(65534, 0x42454E43, 0, 1, 1, 1767225600, b"BENCH\x00RXONLY")
    conflict = record[:-1] + b"!"
    exchange(port, MSG_PING, 1, b"", MSG_PONG, b"")
    print("PASS PING/PONG")
    exchange(port, MSG_CACHE_IMPORT, 2, record, MSG_CACHE_ACK, b"\x01" + record)
    print("PASS exact cache admission (RAM only)")
    exchange(port, MSG_CACHE_IMPORT, 3, record, MSG_CACHE_ACK, b"\x01" + record)
    print("PASS idempotent cache import")
    exchange(port, MSG_CACHE_IMPORT, 4, conflict, MSG_CACHE_ACK, b"\x00" + conflict)
    print("PASS conflicting record rejected")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument("--baud", type=int, default=921600)
    parser.add_argument("--isolated-rx-only", action="store_true", required=True)
    args = parser.parse_args()
    import serial
    with serial.Serial(args.port, args.baud, timeout=0.05, write_timeout=2) as port:
        port.reset_input_buffer()
        run_smoke(port)

if __name__ == "__main__":
    main()
