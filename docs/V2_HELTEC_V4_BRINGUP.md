# Stage 4A — Heltec V4 RX-only build

Do not flash until the exact PCB revision, radio band and flash capacity are confirmed. These images target the 915 MHz variant and 16 MB flash; no regulatory compliance or measured RF output is claimed.

Heltec's hardware update log (2026-02-25, V4.3.1) changes FEM control from GPIO46 to GPIO5. Official LNA guide identifies GPIO2 as CSD, GPIO5 as CTX and SX1262 DIO2 as CPS on V4.3. The 4.2 legacy profile uses GPIO2/46. The default unconfirmed profile refuses radio initialization. Other revisions need a separate check. Sources:
- https://wiki.heltec.org/docs/devices/open-source-hardware/esp32-series/lora-32/wifi-lora-32-v4/hardware-update-log
- https://github.com/HelTecAutomation/HeltecWiKi/blob/main/news/lna/lna.md
- https://resource.heltec.cn/download/WiFi_LoRa_32_V4/datasheet/WiFi_LoRa_32_V4.2.0.pdf

CI builds both explicit profiles with ESP-IDF v5.5.6, checks RF TX and ADR disabled, and packages app/ELF/bootloader/partition files and hashes. No board programming by CI. Separate native USB serial/JTAG console and external UART1 (43 TX / 44 RX, 921600, 3.3V TTL, common ground). USB console is NOT the binary TV Box UART. No RS232 voltage levels. Initial goal: boot log RF_TX_LOCKED and BRINGUP_READY, SX1262 register readback and discovery RX configuration. The FSM is not ticked and the HAL transmit function is locked. OLED is not initialized by this firmware. Firmware does not erase NVS on initialization failure.

Local build in a clean checkout, choose one revision:
    idf.py -B build_v4 -D SDKCONFIG="$PWD/sdkconfig.v4" -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.heltec_v4_43_rxonly" set-target esp32s3
    idf.py -B build_v4 build

Before flashing: connect matching antenna, verify PCB marking, USB enumeration and flash ID; preserve factory firmware/partition contents with a backup if desired. Do not erase flash or burn eFuses. Select programming offsets from verified build metadata, not guesses. Physical tests and serial integration remain pending. RF transmit requires a later explicitly authorized experimental image; FEM transmit timing and output power remain unvalidated.

## External SX1262 preparation

The external profile no longer falls through to Heltec V4. It requires explicit hardware confirmation and mandatory SPI/NSS/reset/BUSY/DIO1 pins. Default template is not flashable for a working radio. External SX1262 and SX1268 are selected separately, DIO3 TCXO voltage and DIO2 switch are explicit, and invalid TCXO voltages fail closed. TCXO codes follow Semtech's sx126x_tcxo_ctrl_voltages_e. Modules with independently controlled RXEN/TXEN or FEM need separate review; do not repurpose the Heltec FEM GPIOs. CI checks template builds for ESP32 and ESP32-S3; no external board artifact is published. Hardware model, RF band, antenna, wiring and supply remain to be confirmed.

## Local physical gate

1. Clean worktree at the validated commit; keep local changes, stash, main and other branches intact. Verify PCB revision and RF variant using board marking/model, not USB enumeration alone. Confirm detected chip, flash ID and flash capacity. Back up existing flash before first project image if possible; never erase whole flash or modify eFuses.
2. Build the appropriate V4 RX-only image with a fresh sdkconfig. Verify revision, RF_TX disabled, ADR disabled and console. Select actual serial port by stable physical path and verify flash offsets and boot/partition layout before programming. Full normal image programming only if necessary and explicitly authorized; app-only only when the existing layout and bootloader are compatible.
3. Capture boot logs and confirm RF_TX_LOCKED, BRINGUP_READY and no resets/errors for 30 s. SX1262 init verifies RX gain register readback. This proves basic SPI and configuration, not RF reception performance.
4. Optional separate 3.3V USB-TTL adapter (cross TX/RX, common GND, no adapter power feed) on configured TV Box UART. Run python -m tvbox_daemon.bench_serial --port <adapter> --isolated-rx-only against isolated RX-only firmware. Verify PONG, exact CACHE_ACK, duplicate and conflict rejection. Do not use console port as binary bridge. Missing adapter = pending, not failure. Test is RAM-only on ESP32; SQLite transaction tests are host-side.
5. Identify second module and prepare local verified configuration from template. If exact switch or supply configuration is unknown, stop its hardware test and report. No RF transmit in this gate. Report PASS/PARTIAL/FAIL with commit, configs, hashes, wiring evidence and raw logs.
