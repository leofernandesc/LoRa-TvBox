# Agent guidance — LoRa-TvBox RA-02 bench

- Work in `feature/ra02-esp32-bench`; do not merge bench pinout or SX1278 driver into Heltec V4/SX1262 without a reviewed radio abstraction.
- Current milestone: **stage 2B.1**: use the validated SX1278 probe/LoRa standby plus fixed, readback-checked LoRa RX-only setup (433.920 MHz / BW125 / SF7 / CR4/5 / CRC). No PA writes or TX path. Preserve safe mode whitelist and per-node build profiles.
- Before enabling RF, confirm RA-02 and antenna variants, connectors, power integrity, and the allowed radio settings for the location.
- Keep ESP-IDF components separate from host-testable byte-level logic; validate with `./tools/test_host.sh`.
- Do not claim ESP-IDF build or on-device validation without actually executing them.
- Use ESP-IDF v5.5.6 `esp32` documentation, not `esp32s3` or current `latest` APIs without validation.
- User authorized publishing consolidated project deliveries directly to this feature branch. Keep the main branch unchanged, use one coherent commit per delivery, and do not merge without authorization.
