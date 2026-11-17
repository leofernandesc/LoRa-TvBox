# Agent guidance — LoRa-TvBox RA-02 bench

- Work in `feature/ra02-esp32-bench`; do not merge bench pinout or SX1278 driver into Heltec V4/SX1262 without a reviewed radio abstraction.
- Current milestone: **stage 2B.2E**: keep previously validated locked TX FSM and FIFO diagnostics; add a fail-closed RF preflight calculation (measured conducted power, antenna gain, feed loss, uncertainty and documented regulatory/lab evidence). The default firmware has all evidence unset and must log BLOCKED. The calculation never authorizes TX and there is still no PA/TX API.
- Before enabling RF, confirm RA-02 and antenna variants, connectors, power integrity, and the allowed radio settings for the location.
- Keep ESP-IDF components separate from host-testable byte-level logic; validate with `./tools/test_host.sh`.
- Do not claim ESP-IDF build or on-device validation without actually executing them.
- Use ESP-IDF v5.5.6 `esp32` documentation, not `esp32s3` or current `latest` APIs without validation.
- User authorized publishing consolidated project deliveries directly to this feature branch. Keep the main branch unchanged, use one coherent commit per delivery, and do not merge without authorization.
