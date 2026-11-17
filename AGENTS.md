# Agent guidance — LoRa-TvBox RA-02 bench

- Work in `feature/ra02-esp32-bench`; do not merge bench pinout or SX1278 driver into Heltec V4/SX1262 without a reviewed radio abstraction.
- Current milestone: **stage 2B.2C**: validate a single PING written to the SX1278 TX FIFO and read back by SPI while the transceiver remains in standby. No radio TX mode (0x8B), no PA changes or RF emission. Preserve RX behavior, isolated node profiles and the RF gate.
- Before enabling RF, confirm RA-02 and antenna variants, connectors, power integrity, and the allowed radio settings for the location.
- Keep ESP-IDF components separate from host-testable byte-level logic; validate with `./tools/test_host.sh`.
- Do not claim ESP-IDF build or on-device validation without actually executing them.
- Use ESP-IDF v5.5.6 `esp32` documentation, not `esp32s3` or current `latest` APIs without validation.
- User authorized publishing consolidated project deliveries directly to this feature branch. Keep the main branch unchanged, use one coherent commit per delivery, and do not merge without authorization.
