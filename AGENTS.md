# Agent guidance — LoRa-TvBox RA-02 bench

- Work on `feature/ra02-esp32-bench`; do not modify or merge into `main`.
- Current milestone: **2B.2P persistent receiver inbox**. Stage 2B.2O passed physically on NODE_A: its NVS queue recovered after normal reset and USB power cycle; no RF was sent. Stage 2B.2P implementation, host/sanitizer tests, four ESP-IDF builds and ELF audits passed; physical NODE_B inbox recovery and DATA/ACK_DURABLE remain untested. ACK_DURABLE uses experimental frame type 0x05 and follows confirmed NVS commit. Do not flash or transmit without specific current authorization.
- The normal firmware must remain TX-locked. Experimental PING/PONG, DATA/ACK, and queue images are separate opt-in profiles. Queue receive requires UART ARM on NODE_B; NODE_A requires ADD then explicit SEND <sequence>. Never add TX at boot, periodic sends, automatic forwarding, or retries.
- ACKED_VOLATILE means peer validation in RAM. ACKED_DURABLE means the peer reported a committed local inbox snapshot. Neither means end-to-end delivery; keep the sender copy until explicit DROP. A durable ACK must not be constructed before storage succeeds.
- Preserve the validated RA-02/SX1278 10 ms settling delay before `RegOpMode` readback and the existing radio profile/power unless evidence justifies a change.
- Keep codec/session logic host-testable and independent of SX1278 registers. Keep physical radio operations in `ra02_radio`; do not spread register details into protocol code.
- Use ESP-IDF v5.5.6 for target `esp32`. Consult the Espressif documentation MCP and verify version-specific APIs in the installed SDK.
- Run `./tools/test_host.sh`; run `SANITIZE=1 ./tools/test_host.sh` for ASan/UBSan when session/protocol code changes. Keep per-node build and `sdkconfig` directories separate.
- Never claim a build, flash, boot, or radio result unless it was actually run. Do not flash or transmit RF unless the current request explicitly authorizes that action.
- Preserve local user work, `.config/`, and stashes. Publish only reviewed changes to the bench branch; no force push.
- NVS queue/inbox snapshots are local persistence only. Keep explicit `nvs_commit`, never erase NVS automatically, never auto-send after boot, and never reinterpret `ACKED_VOLATILE` as remote durable storage. Preserve NODE_A snapshot-v1 decoding when evolving the format. Test persistence with deterministic host backends before any physical test.
- Snapshot v2 adds `ACKED_DURABLE` and `STORED_DURABLE`; retain v1 decoding. NODE_B's inbox must use its independent `ltv_inbox` namespace and must be committed before ACK_DURABLE. A storage timeout or write error must never produce a positive durable ACK.
