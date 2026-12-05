"""CLI service bridging Repurposed Armbian TV Box SQLite Store with ESP32 LoRa node."""

from __future__ import annotations
import argparse
import struct
import time

from .cobs_bridge import (
    MSG_PING,
    MSG_PUSH_TX_ITEM,
    MSG_RX_INGEST_ITEM,
    MSG_SACK_REPORT,
    MSG_STORAGE_ACK,
    pack_tvb_frame,
    unpack_tvb_frame,
)
from .sqlite_store import TvBoxSqliteStore


class TvBoxDaemonEngine:
    """Processes COBS frames between the ESP32 LoRa controller and SQLite store."""

    def __init__(self, store: TvBoxSqliteStore, is_gateway: bool = False) -> None:
        self.store = store
        self.is_gateway = is_gateway
        self.tx_seq = 1

    def handle_esp32_frame(self, wire_frame: bytes) -> bytes | None:
        msg_type, seq, body = unpack_tvb_frame(wire_frame)

        if msg_type == MSG_RX_INGEST_ITEM and len(body) >= 9:
            # body layout: origin_id(u16 BE), bundle_seq(u32 BE), frag_idx(u8), frag_total(u8), prio(u8), payload...
            origin_id, bundle_seq, frag_idx, frag_total, prio = struct.unpack(">HIBBB", body[:9])
            payload = body[9:]
            self.store.store_bundle_fragment(origin_id, bundle_seq, frag_idx, frag_total, prio, payload)
            ack_body = bytes([1 if self.is_gateway else 0])
            return pack_tvb_frame(MSG_STORAGE_ACK, seq, ack_body)

        if msg_type == MSG_SACK_REPORT and len(body) >= 10:
            peer_id, gw_flag, origin_id, bundle_seq, frag_idx = struct.unpack(">HBHIB", body[:10])
            self.store.record_sack_confirmation(
                [(origin_id, bundle_seq, frag_idx)],
                peer_id=peer_id,
                gateway_custody=bool(gw_flag),
            )
            return pack_tvb_frame(MSG_STORAGE_ACK, seq, b"\x01")

        return None

    def build_ping(self) -> bytes:
        seq = self.tx_seq & 0xFF
        self.tx_seq += 1
        return pack_tvb_frame(MSG_PING, seq, b"")

    def build_hot_tx_frames(self, limit: int = 16) -> list[bytes]:
        frames: list[bytes] = []
        for item in self.store.select_hot_tx_window(limit=limit):
            seq = self.tx_seq & 0xFF
            self.tx_seq += 1
            body = bytes([item["priority"] & 0x03]) + item["payload"]
            frames.append(pack_tvb_frame(MSG_PUSH_TX_ITEM, seq, body))
        return frames


def main() -> None:
    parser = argparse.ArgumentParser(description="LoRa-TvBox Armbian SQLite DTN Daemon")
    parser.add_argument("--db", default="tvbox_dtn.sqlite3", help="SQLite database path")
    parser.add_argument("--serial", default=None, help="UART/USB serial port (e.g. /dev/ttyACM0 or COM3)")
    parser.add_argument("--baud", type=int, default=921600, help="Serial baud rate")
    parser.add_argument("--gateway", action="store_true", help="Run as terrestrial Gateway node")
    args = parser.parse_args()

    store = TvBoxSqliteStore(args.db)
    engine = TvBoxDaemonEngine(store, is_gateway=args.gateway)

    if args.serial is None:
        print(
            f"[TvBoxDaemon] Database initialized at {args.db} "
            f"(active_bundles={store.count_active_bundles()}, readings={store.count_readings()}). "
            "Pass --serial /dev/ttyACM0 to attach live ESP32 bridge."
        )
        store.close()
        return

    import serial  # type: ignore

    with serial.Serial(args.serial, args.baud, timeout=0.05) as ser:
        ser.write(engine.build_ping())
        buf = bytearray()
        last_ping = time.monotonic()
        while True:
            chunk = ser.read(512)
            if chunk:
                for b in chunk:
                    buf.append(b)
                    if b == 0x00:
                        try:
                            reply = engine.handle_esp32_frame(bytes(buf))
                            if reply:
                                ser.write(reply)
                        except ValueError:
                            pass
                        buf.clear()
            if time.monotonic() - last_ping >= 2.0:
                ser.write(engine.build_ping())
                last_ping = time.monotonic()


if __name__ == "__main__":
    main()
