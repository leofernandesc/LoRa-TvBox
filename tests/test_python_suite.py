"""Automated Python tests for TV Box SQLite Store, COBS Bridge, Telemetry Codec, and Simulator."""

from __future__ import annotations
import struct
import tempfile
import unittest
from pathlib import Path

from sim.dtn_sim import simulate_mobile_pass, simulate_port_contention
from sim.lora_phy import LoRaProfile, lora_time_on_air_s
from tvbox_daemon.cobs_bridge import (
    MSG_DURABLE_INGEST, MSG_DURABLE_RECEIPT, MSG_CACHE_IMPORT, MSG_SACK_REPORT,
    pack_record, unpack_record, pack_tvb_frame, unpack_tvb_frame,
)
from tvbox_daemon.daemon import TvBoxDaemonEngine
from tvbox_daemon.sqlite_store import TvBoxSqliteStore
from tvbox_daemon.telemetry_codec import (
    EPOCH_2026_UTC,
    SensorSample,
    decode_chunk,
    decode_sample,
    encode_chunk,
    encode_sample,
)


class LoRaTvBoxPythonSuite(unittest.TestCase):
    def test_cobs_roundtrip_and_crc(self) -> None:
        payload = b"\x00\x11\x00\x22HELLO_TVBOX\x00\xFF"
        wire = pack_tvb_frame(0x10, 7, payload)
        self.assertEqual(wire[-1], 0)
        self.assertNotIn(0, wire[:-1])
        mtype, seq, body = unpack_tvb_frame(wire)
        self.assertEqual((mtype, seq, body), (0x10, 7, payload))

        bad = bytearray(wire)
        bad[2] ^= 0x01
        with self.assertRaises(ValueError):
            unpack_tvb_frame(bytes(bad))

    def test_telemetry_single_and_chunk(self) -> None:
        samples = [
            SensorSample(
                origin_id=3,
                sequence=500 + i,
                timestamp_utc=EPOCH_2026_UTC + 1000 + i * 20,
                latitude_deg=-3.1050 - i * 0.0002,
                longitude_deg=-60.0120 + i * 0.0003,
                speed_kmh=24.0,
                temperature_c=29.5 + (i % 2) * 0.25,
                humidity_pct=82.0,
                co_ppm=18.0 + i * 2,
                co2_ppm=432.0 + i * 4,
            )
            for i in range(30)
        ]
        raw0 = encode_sample(samples[0])
        self.assertEqual(len(raw0), 18)
        dec0 = decode_sample(raw0)
        self.assertAlmostEqual(dec0.latitude_deg, samples[0].latitude_deg, places=4)

        chunk_bytes, count = encode_chunk(samples, max_bytes=240)
        self.assertEqual(count, 30)
        self.assertLessEqual(len(chunk_bytes), 240)
        decoded = decode_chunk(chunk_bytes)
        self.assertEqual(len(decoded), 30)
        self.assertEqual(decoded[-1].sequence, 529)

    def test_sqlite_store_and_daemon_engine(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            db_file = Path(tmp) / "tvbox_test.sqlite3"
            store = TvBoxSqliteStore(db_file)
            engine = TvBoxDaemonEngine(store, is_gateway=False)

            samples = [
                SensorSample(1, 1 + i, EPOCH_2026_UTC + 60 * i, -3.1, -60.0, 20.0, 31.0, 75.0, 12.0, 416.0)
                for i in range(5)
            ]
            chunk_payload, _ = encode_chunk(samples)

            # Ingest telemetry chunk via simulated ESP32 COBS frame
            body = pack_record(1, 10, 0, 1, 1, EPOCH_2026_UTC, chunk_payload)
            wire = pack_tvb_frame(MSG_DURABLE_INGEST, 9, body)
            reply = engine.handle_esp32_frame(wire)
            self.assertIsNotNone(reply)
            rtype, rseq, receipt = unpack_tvb_frame(reply or b"")
            self.assertEqual((rtype, rseq, receipt), (MSG_DURABLE_RECEIPT, 9, b"\x01" + body))
            self.assertEqual(store.count_readings(), 5)
            self.assertEqual(store.count_active_bundles(), 1)

            # Test multi-fragment reassembly & Gateway custody purge
            store.store_bundle_fragment(2, 99, 0, 2, 3, b"PART_ONE_")
            self.assertIsNone(store.reassemble_bundle(2, 99))
            store.store_bundle_fragment(2, 99, 1, 2, 3, b"PART_TWO")
            self.assertEqual(store.reassemble_bundle(2, 99), b"PART_ONE_PART_TWO")

            # Boat SACK keeps active bundle
            store.record_sack_confirmation([(1, 10, 0)], peer_id=5, gateway_custody=False)
            self.assertEqual(len(store.select_hot_tx_window(peer_id=5)), 2)  # skips (1,10,0) for peer 5!
            self.assertEqual(len(store.select_hot_tx_window(peer_id=6)), 3)  # still offered to peer 6!

            # Gateway SACK purges confirmed bundle
            store.record_sack_confirmation([(1, 10, 0)], peer_id=99, gateway_custody=True)
            self.assertEqual(store.count_active_bundles(), 2)
            store.close()

    def test_durable_identity_and_recovery(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "persist.sqlite3"
            store = TvBoxSqliteStore(path)
            self.assertEqual(store.conn.execute("PRAGMA synchronous").fetchone()[0], 2)
            self.assertEqual(store.enqueue_local(42, 1, b"record", 1767225600), 1)
            engine = TvBoxDaemonEngine(store, is_gateway=True)
            body = pack_record(77, 900, 0, 1, 2, 1767225601, b"other boat")
            request = pack_tvb_frame(MSG_DURABLE_INGEST, 4, body)
            for _ in range(2):
                self.assertEqual(unpack_tvb_frame(engine.handle_esp32_frame(request)),
                                 (MSG_DURABLE_RECEIPT, 4, b"\x01" + body))
            conflict = pack_record(77, 900, 0, 1, 2, 1767225601, b"bad")
            self.assertEqual(unpack_tvb_frame(engine.handle_esp32_frame(
                pack_tvb_frame(MSG_DURABLE_INGEST, 5, conflict))),
                (MSG_DURABLE_RECEIPT, 5, b"\x00" + conflict))
            store.conn.execute("CREATE TRIGGER fail_insert BEFORE INSERT ON dtn_bundles "
                               "WHEN NEW.origin_id=88 BEGIN SELECT RAISE(ABORT,'write failure'); END")
            failed = pack_record(88, 1, 0, 1, 1, 0, b"not committed")
            self.assertEqual(unpack_tvb_frame(engine.handle_esp32_frame(
                pack_tvb_frame(MSG_DURABLE_INGEST, 6, failed))),
                (MSG_DURABLE_RECEIPT, 6, b"\x00" + failed))
            self.assertEqual(store.count_active_bundles(), 2)
            self.assertIsNone(engine.handle_esp32_frame(pack_tvb_frame(
                MSG_SACK_REPORT, 7, struct.pack(">HBHIB", 99, 1, 77, 900, 0))))
            store.close()
            store = TvBoxSqliteStore(path)
            self.assertEqual(store.count_active_bundles(), 2)
            self.assertEqual(store.enqueue_local(42, 1, b"next", 1767225602), 2)
            records = []
            for frame in TvBoxDaemonEngine(store).build_hot_tx_frames():
                kind, _, payload = unpack_tvb_frame(frame)
                self.assertEqual(kind, MSG_CACHE_IMPORT)
                records.append(unpack_record(payload))
            self.assertIn((77, 900, 0, 1, 2, 1767225601, b"other boat"), records)
            store.close()

    def test_simulator_toa_and_gain(self) -> None:
        prof = LoRaProfile("V4", 916.7, 500, 7, 5)
        self.assertAlmostEqual(lora_time_on_air_s(prof, 255), 0.099904, places=5)

        legacy = simulate_mobile_pass("legacy_pdf", rel_speed_kmh=50.0, seed=42)
        burst_adr = simulate_mobile_pass("burst_dtn_adr", rel_speed_kmh=50.0, seed=42)
        self.assertGreater(burst_adr.unique_samples_delivered, legacy.unique_samples_delivered * 10)

        c_single = simulate_port_contention(8, 30.0, use_multichannel_cad=False)
        c_multi = simulate_port_contention(8, 30.0, use_multichannel_cad=True)
        self.assertGreater(c_multi["samples_offloaded"], c_single["samples_offloaded"])


if __name__ == "__main__":
    unittest.main()
