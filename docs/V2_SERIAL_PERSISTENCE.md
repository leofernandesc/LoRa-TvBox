# V2 reliability phase 2A — serial identity and SQLite

SQLite is authoritative; ESP32 hot queue is bounded RAM. RF custody remains blocked.

Serial COBS/CRC16 messages: 0x14 CACHE_IMPORT (committed SQLite to RAM), 0x15 CACHE_ACK (RAM admission only), 0x16 DURABLE_INGEST (record to SQLite), 0x17 DURABLE_RECEIPT (after commit). Record: origin u16, sequence u32, fragment index u8, total u8, priority u8, original UTC u32 (zero unknown), payload 0..240 B, big endian. Header 13 B, record max 253 B. ACK/receipt status byte + exact record; 1 accepted, 0 rejected. CRC is not authentication.

SQLite WAL synchronous FULL, atomic local sequence allocation and insertion for single-fragment bundles. Identical duplicate accepted, conflicting known UTC or content rejected; unknown UTC may be enriched. Legacy SACK_REPORT cannot change custody. Daemon periodically sends a 16-item window with exact stop-and-wait CACHE_ACK, so reset can reload it. Firmware imports without renumbering; full cache rejects. Paging, cache eviction of proven durable items, ESP32 outbound DURABLE_INGEST and receipt handling remain next gates. RF DATA still lacks original UTC; reception uptime is not capture time. Do not enable durable RF SACK or gateway custody yet. No physical test or ESP-IDF build claimed.

Tests: C exact record bytes and cache identity/conflict, Python commit receipt, conflicting duplicate, injected SQL write failure, reopen and sequence allocation.
