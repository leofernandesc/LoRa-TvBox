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


## Phase 5C.1 — detached V4 established-session wire envelope

V3 serializers and FSM remain unchanged. For established sessions only, the adapter in dtn_wire_v4.c/h accepts a canonical V3-layout body, sets the version nibble to 4, then appends BE32(counter) and the 16-byte HMAC from phase 5B. The original V4 body (including version/type, session ID, and all payload/control bytes) is authenticated. RX verifies length, structural constraints, session identity and direction before accepting; only successful authentication advances the replay counter or releases the decoded V3-layout body. This internal translated body is NOT a legacy on-air frame and must never be dispatched into the current unauthenticated FSM. Direction and both peer identities are bound through the session keys. DATA origin may be a third-party origin because records can be forwarded.

- DATA: 15 B header + up to 220 B data + 4 B counter + 16 B tag = at most 255 B. Existing 240 B storage limit is unchanged; oversized data is rejected by the new adapter, never truncated. Migration/fragmentation remains a required integration gate.
- EMPTY_TURN: 5 B body + 20 B trailer = 25 B.
- SACK: 21 B body + 20 B trailer = 41 B. The old 4 B MAC slot is reserved zero, not a second MAC. Only volatile acknowledgments and exactly one turn flag accepted; durable and gateway custody flags are forbidden. The SACK sender must match the session direction. State-dependent burst/bitmap validation remains the FSM's job. No ADR changes.
- V3, discovery and handshake are rejected by this adapter. A V4 frame is rejected by the V3 version parser. No automatic fallback.
- Host known answer generated independently with Python hmac: root 00..1f, IDs 1/2, SID f007, ni 01..10, nr 11..20, V4 DATA body d744f0070104000100000001000103aabbcc, counter 1, tag 82474f38ebd2de6a448e9a873b00760f. Tests also cover byte tampering, sizes, cross-session and reflected messages, replay, gaps, wrong session, forwarding and forbidden custody.

Next phase 5C.2: authenticated V4 OFFER/ACCEPT/CONFIRM encoding covering the entire negotiation transcript, including capabilities, RF, inventory, both nonces and roles; define lost-confirm handling. Then specify lossless migration/fragmentation and integrate only after all gates. No real RF authentication, confidentiality, key provisioning, firmware flashing or durable custody in 5C.1.


## Phase 5C.2 — detached V4 authenticated handshake

Four messages on discovery modulation: OFFER, ACCEPT, CONFIRM (type 7), CONFIRM_ACK (type 8). OFFER and ACCEPT preserve the canonical V3 negotiation body with version nibble 4, append a 16 B sender nonce, 16 B phase-5B proof and 16 B transcript tag (127–199 B). CONFIRM has an 8 B version/type/IDs/session header, 16 B phase-5B proof and 16 B transcript tag (40 B). CONFIRM_ACK has the same header with reversed IDs/type 8 and 16 B transcript tag (24 B). All integers BE. No secrets transmitted. Phase 5B derivation is unchanged.

Transcript tag = first 16 B HMAC-SHA256 over ASCII label (no NUL) followed by three BE16-length-prefixed byte strings. OFFER label LTV4-HS-OFFER uses empty, empty, own prefix excluding tag. ACCEPT LTV4-HS-ACCEPT uses complete OFFER, empty, own prefix. CONFIRM LTV4-HS-CONFIRM uses complete OFFER, complete ACCEPT, own prefix. ACK LTV4-HS-ACK uses complete OFFER, complete ACCEPT, own header. OFFER/ACCEPT use root, CONFIRM uses initiator-to-responder key, ACK uses responder-to-initiator key. ACK is generated only after verifying CONFIRM; CONFIRM is deterministic for the transcript. Full inventory and negotiated fields are authenticated, but semantic RF/channel/role policy is the future integration's responsibility. Independent Python HMAC vectors for IDs 1/2, SID f007, root 00..1f, ni 01..10, nr 11..20, capabilities=1, channel=0, SF7/BW125/CR5, burst=8, empty inventory: tags 49ae3d9fa3aa1fb38620132c717141ca, b9bf93cffe0748b13fd7877e8281e2a0, f64ab79d4179c7564d812eb04d9a55b7, 2434ac6af24b4cc40365be0013d25286.

Initiator session is released only after verified ACK; responder after verified CONFIRM, and integration must send ACK before DATA. Exact duplicate OFFER while waiting CONFIRM returns cached ACCEPT; exact duplicate ACCEPT while waiting ACK returns cached CONFIRM; exact duplicate CONFIRM on ready responder returns cached ACK without resetting counters or session. Invalid RX does not replace an established context. Caller owns retry deadlines, discovery modulation, backoff and expiry; ACK loss across RF switching still requires explicit FSM design (e.g. confirmation retry window and bounded recovery). No liveness guarantee from four messages alone; replayed OFFER can induce a fresh challenge. Never use peer inventory, modulation, or ACK as a custody receipt before policy validation. No FSM changes, no firmware flash, no automatic legacy downgrade, no custody or confidentiality. Next 5C.3 lossless migration/fragmentation.
