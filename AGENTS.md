# Agent guidance — LoRa-TvBox RA-02 bench

- Work in `feature/ra02-esp32-bench`; do not merge bench pinout or SX1278 driver into Heltec V4/SX1262 without a reviewed radio abstraction.
- Current milestone: **SPI-only read of SX1278 RegVersion**. No RF frequency, PA, TX or LoRa session configuration.
- Before enabling RF, confirm RA-02 and antenna variants, connectors, power integrity, and the allowed radio settings for the location.
- Keep ESP-IDF components separate from host-testable byte-level logic; validate with `./tools/test_host.sh`.
- Do not claim ESP-IDF build or on-device validation without actually executing them.
- Use ESP-IDF v5.5.6 `esp32` documentation, not `esp32s3` or current `latest` APIs without validation.
- Do not commit or push without user approval; consolidate related work into a single coherent commit.
