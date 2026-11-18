# Agent guidance — LoRa-TvBox RA-02 bench

- Work on `feature/ra02-esp32-bench`; do not modify or merge into `main`.
- Current milestone: **2B.2M DATA/ACK**, software validation and one physical NODE_A→NODE_B DATA / NODE_B→NODE_A ACK session passed on 17/11/2026. This short run is not range, EIRP, persistence, DTN, or reliability characterization.
- The normal firmware must remain TX-locked. Experimental PING/PONG and DATA/ACK images are separate opt-in profiles. DATA/ACK requires `CONFIG_LTV_MANUAL_RF_PING` and `CONFIG_LTV_MANUAL_DATA_ACK_SESSION`, then UART commands `ARM` (NODE_B) and `START` (NODE_A). Never add TX at boot, periodic sends, or automatic retries.
- Preserve the validated RA-02/SX1278 10 ms settling delay before `RegOpMode` readback and the existing radio profile/power unless evidence justifies a change.
- Keep codec/session logic host-testable and independent of SX1278 registers. Keep physical radio operations in `ra02_radio`; do not spread register details into protocol code.
- Use ESP-IDF v5.5.6 for target `esp32`. Consult the Espressif documentation MCP and verify version-specific APIs in the installed SDK.
- Run `./tools/test_host.sh`; run `SANITIZE=1 ./tools/test_host.sh` for ASan/UBSan when session/protocol code changes. Keep per-node build and `sdkconfig` directories separate.
- Never claim a build, flash, boot, or radio result unless it was actually run. Do not flash or transmit RF unless the current request explicitly authorizes that action.
- Preserve local user work, `.config/`, and stashes. Publish only reviewed changes to the bench branch; no force push.
