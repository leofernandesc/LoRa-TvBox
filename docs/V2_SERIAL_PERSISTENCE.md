# V2 reliability phase 2A — serial identity and SQLite

SQLite is authoritative; ESP32 hot queue is bounded RAM. RF custody remains blocked.

Serial COBS/CRC16 messages: 0x14 CACHE_IMPORT (committed SQLite to RAM), 0x15 CACHE_ACK (RAM admission only), 0x16 DURABLE_INGEST (record to SQLite), 0x17 DURABLE_RECEIPT (after commit). Record: origin u16, sequence u32, fragment index u8, total u8, priority u8, original UTC u32 (zero unknown), payload 0..240 B, big endian. Header 13 B, record max 253 B. ACK/receipt status byte + exact record; 1 accepted, 0 rejected. CRC is not authentication.

SQLite WAL synchronous FULL, atomic local sequence allocation and insertion for single-fragment bundles. Identical duplicate accepted, conflicting known UTC or content rejected; unknown UTC may be enriched. Legacy SACK_REPORT cannot change custody. Daemon periodically sends a 16-item window with exact stop-and-wait CACHE_ACK, so reset can reload it. Firmware imports without renumbering; full cache rejects. Paging, cache eviction of proven durable items, ESP32 outbound DURABLE_INGEST and receipt handling remain next gates. RF DATA still lacks original UTC; reception uptime is not capture time. Do not enable durable RF SACK or gateway custody yet. No physical test or ESP-IDF build claimed.

Tests: C exact record bytes and cache identity/conflict, Python commit receipt, conflicting duplicate, injected SQL write failure, reopen and sequence allocation.

## Phase 2B — asynchronous ESP32-to-SQLite path

The firmware loop now drains at most 512 serial bytes per tick and pumps at most one persistence request. The portable tvbox_persistence module walks active RAM records round-robin, skips records already imported from committed SQLite, and sends DURABLE_INGEST. A single transaction stays in flight for at most 1 s. Timeout or negative receipt leaves the record intact and permits the next candidate after 100 ms. Retries use a new serial sequence and the same immutable record. A matched positive receipt must echo sequence, status, length and exact bytes; it is compared against the live cache item before setting sqlite_backed. Unrelated/stale/altered receipts do not mark data. No gateway flag or RF custody is emitted or accepted; no cache eviction is enabled. This is a trusted local serial link, not cryptographic authentication.

RF DATA v2 has no capture UTC field, so incoming radio frames store zero (unknown) instead of receiver uptime. Known UTC from SQLite import is preserved locally; a later radio format revision must transport it across hops. Telemetry's own encoded timestamp is unchanged. Sender retention is still enforced; volatile RF SACK suppression across reconnection, cache paging and session repair remain open. A reset before local commit can lose an uncommitted RAM copy; the original sender must retain and retry.

Host regression tests cover exact record serialization, unrelated sequence/body/status, negative receipt, timeout, round-robin retry, already-backed skip, duplicate/late receipt, changed live item, and no purge. Physical UART/SQLite integration and ESP-IDF build are not claimed by this commit.
