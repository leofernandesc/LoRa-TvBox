"""SQLite WAL Store-Carry-Forward Persistence Engine for Repurposed Linux TV Box."""

from __future__ import annotations
import sqlite3
import time
from pathlib import Path
from typing import Iterable

from .telemetry_codec import CHUNK_MAGIC, SINGLE_BYTES, SensorSample, decode_chunk, decode_sample


class TvBoxSqliteStore:
    """Durable DTN Store-Carry-Forward repository backed by SQLite in WAL mode."""

    def __init__(self, db_path: str | Path) -> None:
        self.db_path = str(db_path)
        self.conn = sqlite3.connect(self.db_path)
        self.conn.row_factory = sqlite3.Row
        self._init_schema()

    def _init_schema(self) -> None:
        cur = self.conn.cursor()
        cur.execute("PRAGMA journal_mode=WAL;")
        cur.execute("PRAGMA synchronous=NORMAL;")
        cur.executescript(
            """
            CREATE TABLE IF NOT EXISTS dtn_bundles (
                origin_id       INTEGER NOT NULL,
                bundle_seq      INTEGER NOT NULL,
                frag_idx        INTEGER NOT NULL,
                frag_total      INTEGER NOT NULL,
                priority        INTEGER NOT NULL,
                created_at_s    INTEGER NOT NULL,
                payload         BLOB    NOT NULL,
                replica_count   INTEGER NOT NULL DEFAULT 1,
                acked_peers_csv TEXT    NOT NULL DEFAULT '',
                gateway_purged  INTEGER NOT NULL DEFAULT 0,
                PRIMARY KEY (origin_id, bundle_seq, frag_idx)
            );

            CREATE INDEX IF NOT EXISTS idx_dtn_pending
                ON dtn_bundles (gateway_purged, priority, replica_count, created_at_s DESC);

            CREATE TABLE IF NOT EXISTS environmental_readings (
                origin_id       INTEGER NOT NULL,
                sample_seq      INTEGER NOT NULL,
                timestamp_utc   INTEGER NOT NULL,
                latitude_deg    REAL    NOT NULL,
                longitude_deg   REAL    NOT NULL,
                speed_kmh       REAL    NOT NULL,
                temperature_c   REAL    NOT NULL,
                humidity_pct    REAL    NOT NULL,
                co_ppm          REAL    NOT NULL,
                co2_ppm         REAL    NOT NULL,
                gps_fix_valid   INTEGER NOT NULL,
                sensor_flags    INTEGER NOT NULL,
                ingested_at_s   INTEGER NOT NULL,
                PRIMARY KEY (origin_id, sample_seq)
            );
            """
        )
        self.conn.commit()

    def store_bundle_fragment(
        self,
        origin_id: int,
        bundle_seq: int,
        frag_idx: int,
        frag_total: int,
        priority: int,
        payload: bytes,
        created_at_s: int | None = None,
    ) -> bool:
        """Idempotently persist a bundle/fragment and auto-extract telemetry readings.
        Returns True if newly inserted, False if duplicate."""
        ts = int(created_at_s if created_at_s is not None else time.time())
        cur = self.conn.execute(
            """
            INSERT OR IGNORE INTO dtn_bundles
                (origin_id, bundle_seq, frag_idx, frag_total, priority, created_at_s, payload)
            VALUES (?, ?, ?, ?, ?, ?, ?)
            """,
            (origin_id, bundle_seq, frag_idx, frag_total, priority, ts, payload),
        )
        inserted = cur.rowcount > 0

        # Auto-unpack single-fragment compressed telemetry chunks or standalone 18B records
        if inserted and frag_total == 1 and payload:
            samples: list[SensorSample] = []
            if payload[0] == CHUNK_MAGIC:
                try:
                    samples = decode_chunk(payload)
                except ValueError:
                    samples = []
            elif len(payload) == SINGLE_BYTES:
                try:
                    samples = [decode_sample(payload)]
                except ValueError:
                    samples = []
            if samples:
                self._insert_samples(samples, ts)

        self.conn.commit()
        return inserted

    def _insert_samples(self, samples: Iterable[SensorSample], ingested_at_s: int) -> None:
        self.conn.executemany(
            """
            INSERT OR IGNORE INTO environmental_readings (
                origin_id, sample_seq, timestamp_utc, latitude_deg, longitude_deg,
                speed_kmh, temperature_c, humidity_pct, co_ppm, co2_ppm,
                gps_fix_valid, sensor_flags, ingested_at_s
            ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            """,
            [
                (
                    s.origin_id,
                    s.sequence,
                    s.timestamp_utc,
                    s.latitude_deg,
                    s.longitude_deg,
                    s.speed_kmh,
                    s.temperature_c,
                    s.humidity_pct,
                    s.co_ppm,
                    s.co2_ppm,
                    int(s.gps_fix_valid),
                    s.sensor_flags,
                    ingested_at_s,
                )
                for s in samples
            ],
        )

    def select_hot_tx_window(self, peer_id: int = 0, limit: int = 32) -> list[dict]:
        """Return prioritized unpurged bundles not yet ACKed by peer_id."""
        rows = self.conn.execute(
            """
            SELECT origin_id, bundle_seq, frag_idx, frag_total, priority,
                   created_at_s, payload, replica_count, acked_peers_csv
            FROM dtn_bundles
            WHERE gateway_purged = 0
            ORDER BY priority ASC, LENGTH(payload) ASC, replica_count ASC, created_at_s DESC
            """
        ).fetchall()

        selected: list[dict] = []
        peer_tok = str(peer_id)
        for r in rows:
            if peer_id and r["origin_id"] == peer_id:
                continue
            peers = set(filter(None, r["acked_peers_csv"].split(",")))
            if peer_id and peer_tok in peers:
                continue
            selected.append(dict(r))
            if len(selected) >= limit:
                break
        return selected

    def record_sack_confirmation(
        self,
        confirmed_keys: list[tuple[int, int, int]],
        peer_id: int,
        gateway_custody: bool,
    ) -> int:
        """Apply Selective ACK: keep on boat-to-boat hop, purge on authenticated Gateway Custody."""
        updated = 0
        for origin_id, bundle_seq, frag_idx in confirmed_keys:
            if gateway_custody:
                cur = self.conn.execute(
                    """
                    UPDATE dtn_bundles
                    SET gateway_purged = 1
                    WHERE origin_id = ? AND bundle_seq = ? AND frag_idx = ? AND gateway_purged = 0
                    """,
                    (origin_id, bundle_seq, frag_idx),
                )
                updated += cur.rowcount
            else:
                row = self.conn.execute(
                    "SELECT acked_peers_csv, replica_count FROM dtn_bundles WHERE origin_id=? AND bundle_seq=? AND frag_idx=?",
                    (origin_id, bundle_seq, frag_idx),
                ).fetchone()
                if row:
                    peers = set(filter(None, row["acked_peers_csv"].split(",")))
                    if str(peer_id) not in peers:
                        peers.add(str(peer_id))
                        self.conn.execute(
                            """
                            UPDATE dtn_bundles
                            SET acked_peers_csv = ?, replica_count = ?
                            WHERE origin_id = ? AND bundle_seq = ? AND frag_idx = ?
                            """,
                            (",".join(sorted(peers)), row["replica_count"] + 1, origin_id, bundle_seq, frag_idx),
                        )
                        updated += 1
        self.conn.commit()
        return updated

    def reassemble_bundle(self, origin_id: int, bundle_seq: int) -> bytes | None:
        """Reassemble multi-fragment bundle once all fragments 0..frag_total-1 are stored."""
        rows = self.conn.execute(
            """
            SELECT frag_idx, frag_total, payload
            FROM dtn_bundles
            WHERE origin_id = ? AND bundle_seq = ?
            ORDER BY frag_idx ASC
            """,
            (origin_id, bundle_seq),
        ).fetchall()
        if not rows:
            return None
        frag_total = rows[0]["frag_total"]
        if len(rows) < frag_total:
            return None
        if [r["frag_idx"] for r in rows] != list(range(frag_total)):
            return None
        return b"".join(r["payload"] for r in rows)

    def count_readings(self) -> int:
        return int(self.conn.execute("SELECT COUNT(*) FROM environmental_readings").fetchone()[0])

    def count_active_bundles(self) -> int:
        return int(self.conn.execute("SELECT COUNT(*) FROM dtn_bundles WHERE gateway_purged = 0").fetchone()[0])

    def close(self) -> None:
        self.conn.close()
