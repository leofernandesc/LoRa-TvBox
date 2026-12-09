# V2 architecture — phase 3A: bounded turn and burst FSM

Radio wire version is now 3 (architecture remains V2). Older version-2 frames are rejected. Existing DATA header stays 15 bytes, payload 240 bytes. No new RF power/frequency defaults.

- EMPTY_TURN (5 bytes) explicitly gives an empty initiator a way to request peer data. It is not a bundle.
- SACK has exactly one turn decision: HANDOFF, CONTINUE or COMPLETE. Receiver remains on the session channel on CONTINUE; empty sender closes through a new EMPTY_TURN. Six acknowledged rounds max and 60 s session deadline.
- Both ends negotiate the minimum burst window and validate channel/profile echoes. Modulation may be selected by ADR at handshake but remains fixed for the whole session. Mid-session ADR is disabled; re-negotiation is a future task.
- CAD at burst start must succeed and report clear; busy/error defers at least 250 ms. Turn guard 20 ms. RX/SACK deadlines include maximum packet airtime. Control response and inter-packet timing still require hardware validation.
- Volatile SACK is a session-local hint; it cannot increment persistent replica count or purge records. Hints cleared on return to discovery. Unacknowledged slots remain eligible in continuation and later sessions. Bloom/watermark false positives and durable receipt/custody still open.
- Sender aborts on HAL TX failure. Invalid turn flags, peer IDs, burst IDs, slot bounds, negotiated parameters or bitmap outside the burst are rejected. RF authentication remains provisional.
- Host tests include empty initiator, unequal windows, multi-burst transfer, forced CAD busy/backoff and retention. Existing multi-hop tests remain. No physical RF validation or ESP-IDF build claimed by this commit.

Next: targeted deterministic loss and malformed-frame tests, actual ESP32-S3 compile and V4 bring-up with RF disabled by default. Revalidate simulator methodology before reporting throughput.

## Phase 3B — deterministic failure regression

Targeted host tests inject loss after TxDone semantics: one middle DATA, final DATA (partial SACK on guard timeout), entire initial burst, and one SACK followed by receiver RAM reset. Each successful recovery checks exact immutable IDs and payloads, no duplicate rows in RAM, no gateway purge, and sender retention. Single DATA loss requires exactly one retransmitted DATA frame. Invalid SACK tests inject wrong peer, wrong tag, out-of-window bitmap, conflicting turn flags, custody and unknown flag bits, and a receipt at the deadline. Exact frame length and mandatory identity/profile fields are checked in decoders. Expired handshake/SACK waits return to discovery before inspecting queued responses. These are deterministic host/mock-radio tests, not RF measurements. The mock's serialized timing and simplified propagation do not prove real timing, collision or capture behavior. No ESP-IDF build or hardware validation is claimed by this commit.
