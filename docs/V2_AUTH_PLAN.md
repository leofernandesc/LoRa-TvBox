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

## Phase 5B — detached authenticated-session primitives

Implemented in dtn_auth.c/h; no calls from the V3 FSM yet. Root key is a uniformly random, pairwise 32-byte secret supplied by the caller; this is not a password KDF. Caller generates independent 16-byte nonces with a CSPRNG; all-zero or equal nonces rejected, but entropy quality cannot be verified by this API. Future ESP integration must arrange a documented entropy source (esp_random alone may not supply true random output without an enabled entropy source), provision keys without source/log disclosure, and avoid reuse. No persistence of live session context.

Canonical context C = BE16(initiator) || BE16(responder) || BE16(session_id) || nonce_i[16] || nonce_r[16]. Labels below are ASCII without NUL. H(K,x)=HMAC-SHA256; T=first 16 bytes.

- OFFER = T(H(K, "LTV4-OFFER" || C[0:22])). Responder verifies before deriving keys.
- ACCEPT = T(H(K, "LTV4-ACCEPT" || C)). Initiator verifies both identities and nonces through C.
- K_i2r = H(K, "LTV4-I2R" || C); K_r2i = H(K, "LTV4-R2I" || C).
- CONFIRM = T(H(K_i2r, "LTV4-CONFIRM" || C)). Responder stays pending until verified. Initiator becomes active after ACCEPT; integration must send CONFIRM before DATA, and handle lost confirmations explicitly.
- Frame tag = T(H(K_direction, "LTV4-FRAME" || BE32(counter) || BE16(body length) || body)). Body must contain the complete future canonical frame including type, version and all security-relevant fields. Current API accepts 0..255 B as a detached helper, not an on-air size claim.
- Counters start at 1 per direction; strictly increasing on RX, gaps accepted; duplicate or reordered old counters rejected. Only successfully verified frames advance RX. Retransmissions need new counters and existing record identity deduplication. UINT32_MAX may be used once; no wrap. Failed tags cannot advance counters. Reset wipes context. Independent nonce pair prevents old confirm/frame acceptance after reboot; a replayed OFFER can still induce a challenge, so rate limits and availability are future concerns.

Known-answer values independently generated with Python stdlib hmac/hashlib, cross-checked in C against OpenSSL: key 00..1f, ids 1/2, sid f007, ni 01..10, nr 11..20. OFFER f6c7d5e600221ae17676027dbb307945; ACCEPT fa214c0ffaad360e02828849cb23e423; CONFIRM 30bc3836c23552b61c6ed3eae549cd49; frame counter 1 body 00010200ff tag 4cd1bbb254a28497e5c27a7e042c8491. Also tests wrong key/IDs/session/nonce, altered tag/body/length/counter, reflection, pending states, replay and gaps, rekey exhaustion, reset/reboot. Host tests do not prove hardware entropy or physical security.

Next: design full authenticated wire envelope and versioned handshake covering all handshake fields (including modulation, inventories, limits and capabilities), not merely the detached identity proof; handle final confirmation loss and authenticated control before state change. Avoid downgrades. Detached counter+tag alone costs 20 bytes, so legacy DATA 240 B drops to at most 220 B if all other bytes unchanged. Additional framing may reduce further. Need a deliberate fragmentation/migration plan; existing 240 B records cannot be silently truncated. No production keys, RF changes, firmware flash, custody or confidentiality provided by phase 5B.
