# V2 reliability hardening — phase 1 (containment)

Base: c0537bca60ffc058f60393a6c82dff0219bee9f0. Primary target: Heltec V4 / ESP32-S3 / SX1262, subject to actual board revision and RF band verification.

This branch is NOT deployment-ready. No physical or host execution is claimed by this commit.

## Invariants
- Heartbeat is liveness only. RF SACK is volatile only until per-slot SQLite commit receipts and real gateway authentication are integrated.
- The FSM never purges based on incoming custody flags (including older V2 peers). Low-level store apply_sack remains available for unit-level future integration; it is not a durable authorization boundary.
- Full RAM store rejects new data instead of silently evicting undelivered records. Conflicting duplicates are rejected.
- Legacy PUSH_TX_ITEM is deliberately rejected rather than assigning new identities or claiming durable acceptance. The serial ingestion/cache import and SACK reporting contract is still incomplete.
- NVS initialization errors do not trigger erase. Automatic RF is opt-in via CONFIG_LTV_EXPERIMENTAL_RF_TX (default off). No claim of RF compliance.
- Peer ID is checked in HS_ACCEPT and SACK, but this is not cryptographic authentication.

## Next gates
1. Run C host tests and Python suite; add reproducible CI. Existing simulated gateway custody numbers are invalid under this containment policy; regenerate only after implementing real receipt semantics. The native co-simulation currently uses RAM only.
2. Implement identity-preserving bidirectional serial contract, per-fragment commit receipts, durable counter and original capture timestamp; SQLite transaction durability, reconnect/replay and negative fault tests. Keep the ESP32 store a bounded cache.
3. Repair FSM turn handoff, continuation, CAD and ADR synchronization; pin fixed modulation initially. Validate with deterministic loss/timeout tests.
4. Replace provisional keyed mixer and public prototype key with standard authentication, provisioned keys, peer/session binding and replay protection; only then enable verified gateway custody.
5. Rework telemetry limits (including altitude if required), Bloom recovery and simulation metrics; compare using actual distinct sample IDs.
6. Build ESP32-S3, confirm V4 revision/FEM, band, antenna and USB/UART path, then controlled hardware bring-up. Two compatible radios are required for over-air tests. RA-02 at 433 MHz is not a 915 MHz peer.

## Recorded physical baseline

2026-12-09: 41a5322 passed one complete bidirectional DTN exchange on two Heltec V4.3 boards; see V2_HELTEC_V4_MANUAL_SESSION.md. UART1/SQLite integration and calibrated link metrics remain pending. Start phase 5A as a standalone cryptographic foundation, without changing the validated V3 wire format or enabling custody. See V2_AUTH_PLAN.md. No field deployment.
