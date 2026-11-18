# First physical LoRa PING: controlled prototype image

## Scope and execution status

This is an explicitly opt-in **physical TX/RX test image** for the two external
Ai-Thinker RA-02 (SX1278) radios, connected to ESP32 boards over previously
verified SPI jumper wiring. It is **not** part of the normal TX-locked image.
A one-shot bidirectional physical test was completed on 17/11/2026: each node
reported TxDone and the other decoded a CRC-valid PING with expected sender
and sequence. See the [2B.2K report and evidence](BENCH_RA02_STAGE2B2K_FIRST_BIDIRECTIONAL_RF_LINK.md).

Earlier bench history is recorded in the [2B.2I run](BENCH_RA02_STAGE2B2I_FIRST_PHYSICAL_PING.md)
and the [2B.2J SPI diagnostic](BENCH_RA02_STAGE2B2J_SPI_DIAGNOSTIC.md). The
steps below remain a repeat procedure; this run followed the operator's
confirmation of university authorization for the brief test.

This is the **legacy one-shot PING** procedure. The newer 2B.2L image uses a
single `ARM`/`START` PING/PONG session and its own profile files; see the
[2B.2L session procedure](BENCH_RA02_STAGE2B2L_SESSION_PROCEDURE.md).

- A: WROOM-32D, logical ID 1, physical USB path `usb-0:4` (`/dev/ttyUSB1`
  at the prior bench session).
- B: DevKit V1, logical ID 2, path `usb-0:1` (`/dev/ttyUSB0` previously).
- Both: RA-02 on 3.3 V from USB-powered ESP32, stock antenna on IPEX connector.
- PHY: 433.920 MHz, BW125 kHz, SF7, CR4/5, CRC ON, public sync word,
  explicit header, 8-symbol preamble.
- Each manual `PING` is a 15-byte link packet (4-byte payload `PING`).
- SX1278 `RegPaConfig=0x80`, `RegPaDac=0x84`: **nominal +2 dBm** on PA_BOOST.
  This is **not measured conducted power or EIRP**. Actual module RF output
  path, antenna gain, spurious emissions and legal compliance have not been
  characterized; do not infer certification from this prototype setting.

The factory RA-02 specification documents the IPEX port, 3.3 V supply and
433 MHz TX current. The Semtech SX1278 datasheet documents `RegPaConfig`,
`RegPaDac`, TxDone, IRQ and LoRa operating modes.

## Build (two independent, opt-in images)

Execute from the repository root with ESP-IDF **v5.5.6** activated:

```bash
idf.py -B build/manual-node-a -D "SDKCONFIG=$PWD/build/manual-node-a/sdkconfig" -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-a-manual.defaults" build
idf.py -B build/manual-node-b -D "SDKCONFIG=$PWD/build/manual-node-b/sdkconfig" -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-b-manual.defaults" build
```

Do not reuse old build directories or `sdkconfig` from the default profiles;
the manual feature is compile-time opt-in. The normal profiles
`sdkconfig.bench-node-a.defaults` / `sdkconfig.bench-node-b.defaults` continue
to compile without any physical TX function.

## One short, deliberate A→B / B→A test

1. Check the two intended **physical USB paths** with
   `ls -l /dev/serial/by-path/` before flashing. Antennas remain attached.
   For any repeat, confirm the operating conditions at the test site.
2. Flash and open one monitor per node, using the matching *manual* build:

   ```bash
   idf.py -B build/manual-node-a -D "SDKCONFIG=$PWD/build/manual-node-a/sdkconfig" -p /dev/ttyUSB1 flash monitor
   idf.py -B build/manual-node-b -D "SDKCONFIG=$PWD/build/manual-node-b/sdkconfig" -p /dev/ttyUSB0 flash monitor
   ```

3. Wait for **both** logs to state RX listening at 433.920 MHz. The firmware
   does not transmit while booting or while waiting for manual input.
4. In the **NODE_A** monitor, type `PING` then Enter once. Look for `PHYSICAL
   TxDone` on A and `PHYSICAL RxDone: VALID peer=1 seq=1 bytes=15 crc=OK payload=PING`
   on B.
5. In **NODE_B**, type `PING` then Enter once. Look for `PHYSICAL TxDone` on
   B and `PHYSICAL RxDone: VALID peer=2 seq=1 bytes=15 crc=OK payload=PING` on A.
6. Save both serial logs. Compare expected peer, sequence, CRC/malformed,
   RSSI/SNR. Clearly distinguish a transmitter TxDone from a valid decoded
   reception: one alone does **not** validate the radio link.

The monitor stays RX-active for up to **180 seconds** then returns to
standby and releases SPI. Exactly **one TX attempt per boot** is permitted,
with **no automatic retry**. A 500 ms missing-TxDone timeout aborts the
attempt. An error stops the experiment. Reset only to deliberately repeat.
Do not treat the 180-second *RX* window as a transmission window.

## What a pass means

Both directional tests are PASS only with actual TxDone at the sending radio
**and** a CRC-valid decoded frame with the expected sender at the receiving
radio. If no packet appears, preserve logs and diagnose the **first failing
state**; do not run bulk transmissions or raise output power automatically.

## RF note for prototype use

The exact stock antenna's frequency response/gain and the RA-02 board's RF
path have not been measured. The operator reported university authorization
for the completed brief test; this report does not present that statement as
an EIRP measurement, product certification, or independent regulatory
assessment. For a repeated or expanded test, confirm the conditions that
apply at the site. This test used the lowest PA_BOOST setting coded above.

References:
- [Ai-Thinker Ra-02 V1.1 specification](https://aithinker-static.oss-cn-shenzhen.aliyuncs.com/docs/Public%20Document%20Center/LoRa/lora/Specification/Ra-02_V1.1%20Specification-20171219.pdf)
- [Ai-Thinker RA-02 product page](https://docs.ai-thinker.com/en/Ra-02/index.html)
- [Semtech SX1276/77/78/79 datasheet](https://www.semtech.com/products/wireless-rf/lora-connect/sx1278)
