"""CLI service bridging Repurposed Armbian TV Box SQLite Store with ESP32 LoRa node."""

from __future__ import annotations
import argparse
import sqlite3
import time

from .cobs_bridge import (
    MSG_PING,
    MSG_CACHE_IMPORT,
    MSG_CACHE_ACK,
    MSG_DURABLE_INGEST,
    MSG_DURABLE_RECEIPT,
    pack_record,
    unpack_record,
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

        if msg_type == MSG_DURABLE_INGEST:
            origin_id, bundle_seq, frag_idx, frag_total, prio, created_at_s, payload = unpack_record(body)
            try:
                self.store.store_bundle_fragment(origin_id, bundle_seq, frag_idx,
                                                 frag_total, prio, payload, created_at_s)
            except (ValueError, sqlite3.Error):
                return pack_tvb_frame(MSG_DURABLE_RECEIPT, seq, b"\x00" + body)
            return pack_tvb_frame(MSG_DURABLE_RECEIPT, seq, b"\x01" + body)

        # Legacy storage and unauthenticated SACK_REPORT cannot alter custody.
        # CACHE_ACK is RAM-only.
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
            body = pack_record(item["origin_id"], item["bundle_seq"], item["frag_idx"],
                               item["frag_total"], item["priority"], item["created_at_s"],
                               item["payload"])
            frames.append(pack_tvb_frame(MSG_CACHE_IMPORT, seq, body))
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
        last_cache = 0.0
        pending: list[bytes] = []
        in_flight: bytes | None = None
        sent_at = 0.0
        discard = False
        while True:
            chunk = ser.read(512)
            if chunk:
                for b in chunk:
                    if discard:
                        if b == 0:
                            discard = False
                        continue
                    if len(buf) >= 308:
                        buf.clear()
                        discard = b != 0
                        continue
                    buf.append(b)
                    if b == 0x00:
                        try:
                            msg, seq, body = unpack_tvb_frame(bytes(buf))
                            if msg == MSG_CACHE_ACK and in_flight is not None:
                                _, expected_seq, expected_body = unpack_tvb_frame(in_flight)
                                if seq == expected_seq and body in (b"\x01" + expected_body, b"\x00" + expected_body):
                                    in_flight = None
                            reply = engine.handle_esp32_frame(bytes(buf))
                            if reply:
                                ser.write(reply)
                        except ValueError:
                            pass
                        buf.clear()
            if time.monotonic() - last_ping >= 2.0:
                ser.write(engine.build_ping())
                last_ping = time.monotonic()
            now = time.monotonic()
            # Reload bounded window after reset, with exact stop-and-wait ACK.
            if in_flight is not None and now - sent_at >= 1.0:
                in_flight = None
                pending.clear()
            if in_flight is None and not pending and now - last_cache >= 2.0:
                pending = engine.build_hot_tx_frames(limit=16)
                last_cache = now
            if in_flight is None and pending:
                in_flight = pending.pop(0)
                ser.write(in_flight)
                sent_at = now


if __name__ == "__main__":
    main()
