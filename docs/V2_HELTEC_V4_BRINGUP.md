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
