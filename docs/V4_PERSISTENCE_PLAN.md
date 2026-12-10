# Phase 7 — V4 authenticated DTN and TV Box persistence

Reuse COBS/CRC16 serial types 0x14..0x17 and SQLite WAL FULL from Phase 2. V4 stores received logical records (not radio pieces) in the shared RAM cache. Preserve origin, sequence, fragment index/count, priority, length and bytes; capture UTC remains zero when unavailable from radio. Local SQLite commit is not remote custody; no RF purge, no automatic eviction or legacy fallback. Serial is a trusted local link, not cryptographic authentication.

7.1a: portable C integration regression on actual V4-received 900 B bundle. Test double represents committed fragments, loses first receipt, rejects altered receipt, retries with exact identity, reloads CACHE_IMPORT after relay reset, forwards to C using a new authenticated automatic encounter. No real SQLite or physical UART in this test. Existing physical firmware unchanged.
7.1b: connect real Python daemon/SQLite to C protocol test harness, verify commit/reopen, transaction failure and reload across reset, exact record identity and no custody.
7.2: address cache window paging, durable local sequence ownership, readiness and serial backpressure; integrate isolated V4+serial profile without enabling legacy or unbounded RF. Keep single task ownership; nonblocking/limited serial processing.
7.3: supervised USB/UART and SQLite bench, then combined two-node RF/persistence qualification. Physical three-node forwarding, long-term key protection, calibrated link metrics and field trials remain independent gates.
