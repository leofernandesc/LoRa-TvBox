# Phase 5A — cryptographic foundation and integration gates

Physical baseline: 41a5322. This phase adds a standalone HMAC-SHA-256 adapter (Mbed TLS on ESP-IDF, OpenSSL libcrypto on host), 32-byte key and 16-byte truncated tag, constant-time library comparison, temporary digest cleanup and RFC 4231 known-answer tests. Host tests require OpenSSL development headers (Ubuntu: libssl-dev). No homegrown cryptographic algorithm. RFC: https://www.rfc-editor.org/rfc/rfc4231

The adapter is intentionally NOT called from the current V3 FSM. The existing public prototype key and 32-bit keyed mixer remain insecure; no new security or deployment claim, no RF or wire-format change, no custody enablement. ESP-IDF compile proves build compatibility, not target-side known-answer execution.

Next gates before integrating:
1. Define threat model: passive eavesdropper, outsider injecting/replaying frames, and compromised authorized boat. HMAC authenticates possession of a key, not confidentiality or unique identity under a shared group key.
2. Versioned wire encoding and canonical MAC transcript: protocol/version, type, direction, sender/recipient, fresh session context, burst and slot, length and all payload/control fields. Explicitly reject legacy wire frames in authenticated mode. Do not reuse deterministic 16-bit session ID alone as replay protection.
3. Fresh challenges from hardware RNG on both ends, bind both challenges and identities in handshake/session keys. Anti-replay and reboot tests. No fixed public production secrets, no logging of keys. Provisioning and revocation policy required; fail closed on missing credentials.
4. Quantify overhead and fragment/serial/telemetry compatibility before choosing exact wire format. A 16-byte tag on existing 15-byte DATA header alone reduces 255-byte payload cap from 240 to 224; extra freshness/identity fields may reduce it further. Avoid silently changing payload semantics or dropping existing records. Update host/co-sim/SQLite/serial tests together as required.
5. Only authenticated fresh exchanges may affect session/inventory state in the future mode. Custody requires a separate verified gateway authorization (not merely a shared boat key) and per-record committed durable receipt. It stays off until physical UART/SQLite and adversarial tests pass.
6. Revalidate the two V4.3 nodes with same supervised gate after protocol integration. Current RSSI readouts are unvalidated; ADR stays off for bench.

No firmware flashing needed for phase 5A itself.
