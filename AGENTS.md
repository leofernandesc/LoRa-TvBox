# Agent guidance — LoRa-TvBox RA-02 bench

- Work on `feature/ra02-esp32-bench`; do not modify or merge into `main`.
- Current milestone: **2B.2O persistent queue**. The 2B.2N physical queue exchange passed: `(1,1)` remained PENDING and `(1,2)` became ACKED_VOLATILE and stayed queued. Each TX returned to checked standby before the service restored RX continuous. RX continuous is an intentional idle service state; the physical record explicitly has no final `RegOpMode=0x89` readback after `STATUS`/`LIST`. The 2B.2O code, host/sanitizer tests, ESP-IDF builds and ELF audits pass; physical NVS recovery after reset is still pending.
- The normal firmware must remain TX-locked. Experimental PING/PONG, DATA/ACK, and queue images are separate opt-in profiles. The 2B.2N profile requires CONFIG_LTV_MANUAL_RF_PING and CONFIG_LTV_MANUAL_DTN_QUEUE_SESSION; NODE_B requires UART ARM, and NODE_A requires ADD then explicit SEND <sequence>. Never add TX at boot, periodic sends, automatic forwarding, or retries.
- ACKED_VOLATILE means a matching ACK confirmed validation in the peer RAM only. Keep the queued message until explicit removal; do not claim durable storage or DTN delivery.
- Preserve the validated RA-02/SX1278 10 ms settling delay before `RegOpMode` readback and the existing radio profile/power unless evidence justifies a change.
- Keep codec/session logic host-testable and independent of SX1278 registers. Keep physical radio operations in `ra02_radio`; do not spread register details into protocol code.
- Use ESP-IDF v5.5.6 for target `esp32`. Consult the Espressif documentation MCP and verify version-specific APIs in the installed SDK.
- Run `./tools/test_host.sh`; run `SANITIZE=1 ./tools/test_host.sh` for ASan/UBSan when session/protocol code changes. Keep per-node build and `sdkconfig` directories separate.
- Never claim a build, flash, boot, or radio result unless it was actually run. Do not flash or transmit RF unless the current request explicitly authorizes that action.
- Preserve local user work, `.config/`, and stashes. Publish only reviewed changes to the bench branch; no force push.
- NVS queue snapshots are local persistence only. Keep explicit `nvs_commit`, never erase NVS automatically, never auto-send after boot, and never reinterpret `ACKED_VOLATILE` as remote durable storage. Test persistence with deterministic host backends before requesting a physical reset test.
