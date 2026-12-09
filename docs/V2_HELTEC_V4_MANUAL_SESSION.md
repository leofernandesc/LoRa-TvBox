# Stage 4D — physical bidirectional DTN session (V4.3)

User-reported prior gate: both V4.3 boards at commit 42536de initialized in RX-only mode, RF_TX_LOCKED and BRINGUP_READY, 30 s stable. NODE 1 physical USB path suffix usb-0:1; NODE 2 usb-0:3. Raw logs and hashes remain in the user's local report; not independently reviewed here. UART1 binary smoke tests pending, no adapter. All six CI jobs on 42536de succeeded.

This isolated bench uses the real DTN FSM, not a new PING protocol. Each node seeds three synthetic RAM records (16, 64, 240 B, sequence 1..3, priority recent, unknown original UTC). Neither SQLite nor external UART imports/persistence run in this profile. No durable custody or automatic deletion. Production and RX-only profiles unchanged apart from explicit FEM standby/error cleanup. V4.3 exact supported revision/915 MHz/16 MB must be confirmed as in earlier successful run.

Build each node in a separate directory and sdkconfig with:
    idf.py -B build_bench_n1 -D SDKCONFIG="$PWD/sdkconfig.bench.n1" -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.heltec_v4_43_rxonly;sdkconfig.heltec_v4_43_bench_node1" set-target esp32s3
    idf.py -B build_bench_n1 build

Repeat replacing n1/node1 with n2/node2. Verify CI, profile, node IDs and image/partition compatibility before app-only flash. No full erase or eFuses.

Control: discovery 915.5 MHz BW500 SF8 CR4/5; data configured 916.5 MHz BW500 SF7 CR4/5; CRC on, private sync word, 2 packets per burst. SX1262 programmed +2 dBm in both phases; external FEM can increase radiated power and no EIRP or legal compliance is asserted. Check appropriate experiment authorization, matching antennas and adequate separation. Stop if unexpected behavior. No continuous RF or automatic boot TX. Runtime gate allows 24 TX attempts per node, 30 s maximum armed window, explicit one-attempt-per-boot commands. The 20 ms reply guard applies only to the bench HAL. Peer ID whitelist is not authentication; use isolated bench.

Open BOTH native USB serial ports simultaneously, read continuously (no binary UART protocol on console). Send STATUS newline to each, confirm BENCH_READY node IDs and zero attempts. With user authorization, send ARM newline to NODE 1, wait BENCH_ARMED, then START newline to NODE 2 promptly. NODE 2 sends one explicit beacon; both run the actual handshake, data bursts, SACK and handoff. No periodic beacon. ABORT newline is available between blocking radio operations; no further attempts after finish/abort/timeout. Deadline checked before each TX; a hardware operation may complete after deadline. Reboot to repeat only with explicit reason/authorization. Keep both logs.

PASS on each requires BENCH_RESULT PASS, exact masks 0x7/0x7, six records, three original + three peer payloads (16/64/240 B) and zero purge, at least one handshake, data_tx>=3, SACK in both directions, no timeouts/errors/denied TX, all attempted TX successful, final standby. Capture counters and last RSSI/SNR (integer driver readouts, not calibrated power). If failed, stop and return logs without ad hoc changes. Real RF performance, durable SQLite transfer, gateway auth and network scaling are not validated by this test. 

## Stage 4D retry — CAD transition and diagnostics

User report for 280bd5d: app-only flash PASS both V4.3, NODE 2 sent one successful beacon, NODE 1 recorded RSSI -4 dBm/SNR +13 dB then radio_or_session_error before any TX attempt. NODE 2 aborted, both returned standby and RF lock; no handshake or DATA. Raw logs are with user, not independently inspected. The two code paths differ: send_beacon configures standby before CAD, whereas response CAD previously ran from continuous RX. This is a hypothesis, not a confirmed root cause. Explicit standby before CAD, checked IRQ clear and RX restoration, FEM-off cleanup on errors, bounded SF-aware polling and opcode/stage diagnostics are added. Mock regression rejects direct CAD-from-RX, exercises clear/busy/timeout and recovery. No CAD bypass and no increased RF power. RSSI -4 dBm suggests very strong input; separate nodes further, avoid close antenna coupling. No range/absolute power claim.

Before any RF session: in new app-only bench images run STATUS then CADTEST on each console individually while both are locked. Expect CADTEST PASS, rx=0 cad=0 standby=0 attempts=0 RF_LOCKED=1; busy may be 0 or 1, not a TX permit. If either fails, stop, collect stage/opcode logs and do not ARM/START. If both pass, explicitly authorize one supervised session, same ARM NODE 1 / START NODE 2 and existing criteria. No auto retry. Record all diagnostics if any failure. UART1 and SQLite physical integration still pending.

## Stage 4D.2 — second attempt and RX path observability

User supplied both complete console logs at c449192 (host runner 1f68790). Initial USB resets before ARM/START; both ready with correct IDs, zero attempts. NODE 2 completed one beacon TX; NODE 1 had last RSSI=0 dBm/SNR=12 dB but no TX attempt, no denied TX and no radio error; both reached 30 s limit and standby=0/RF_LOCKED=1. No handshake, DATA or SACK. CADTEST had previously passed on both. The sample does not prove a valid beacon: raw frame, length, IRQ and decoded fields were not recorded. Expected seed inventory digests differ (node 1 0x914437AB, node 2 0xCBB937AB). A rejected/malformed/other packet or a clear/busy CAD result cannot be distinguished from the old logs.

Add exact TX FIFO readback before physical TX in bench profile; raw RX IRQ/length/offset/status fields; first 24 bytes of each frame (full 17-byte beacon); decoded beacon source/count/digest; CAD and HAL errors. No protocol change, no CAD bypass, no RF power increase. Conservative 2 MHz SPI only for bench (was 8 MHz), padded DMA staging with exact bit count and 1 us NSS-to-next-check guard (Semtech SPI BUSY can assert up to 600 ns after NSS rises; Espressif SPI DMA alignment guidance). These are preventive fixes, not a proven root cause. Driver now checks IRQ clear and reports packet-status SPI error rather than silently delivering zero metrics. Host mock covers realistic FIFO offset, 17/255 bytes, signed metrics, bad CRC, insufficient capacity and SPI failure. Keep same isolated two-node one-session gate. No need to repeat CADTEST, board initialization or alter RF settings. Use new binaries only after build validation, app-only flash as before. Capture both complete logs, including BENCH_RX/TX, RX_FIFO, TX_FIFO_VERIFY and BENCH_CAD. If still failing, compare actual beacon bytes before changing any RF/protocol setting. No automatic retries.

## Stage 4D.2 — physical PASS, 2026-12-09

Both complete user-supplied console logs inspected. Firmware 41a5322837ef51bf56f84d7a75c15f04ea1e268f, ESP-IDF 5.5.6, V4.3, 16 MB flash, bench SPI 2 MHz. Local binary SHA-256: NODE 1 d166a6efc51c1fb05339cf36a6431c5f615388c7f11edfbc7c4d8a438b4f8c9e; NODE 2 be5708787818440a157ca344008b664e17664efd9063ceae650b3e5e3a7a2d08 (user-reported build hashes, not independent flash readback). Source pasted terminal transcript SHA-256 52ee96518893b05308245dbe147934ca776e0fe39d21e1b7f5994310c0bcaa9d; raw logs retained locally by operator, not published here.

| Metric | NODE 1 | NODE 2 |
|---|---:|---:|
| TX attempts / successful / denied | 7 / 7 / 0 | 8 / 8 / 0 |
| Beacon TX / completed handshakes | 0 / 1 | 1 / 1 |
| DATA TX / RX | 3 / 3 | 3 / 3 |
| SACK TX / RX | 3 / 2 | 2 / 3 |
| Unique / duplicates / purge | 3 / 0 / 0 | 3 / 0 / 0 |
| Timeouts / errors | 0 / 0 | 0 / 0 |
| Local / peer masks | 0x7 / 0x7 | 0x7 / 0x7 |
| Result / standby / RF lock | PASS / 0 / 1 | PASS / 0 / 1 |

All 12 record checks (6 on each device) exact=1; six unique records transferred (320 payload bytes each direction). 15 successful TX frames, 1027 bytes of DTN wire frames including 730 DATA bytes and 297 control bytes (excludes PHY overhead). Full 17 B beacon matches on both consoles; DATA trace prefixes and lengths match, and full payloads are checked by the receiving firmware. NODE 2 local BENCH_STARTED at 7401 ms and BENCH_RESULT at 8432 ms: 1.031 s elapsed, aggregate useful payload goodput ~4.97 kbps (single short instrumented bidirectional session; not maximum PHY rate or statistically characterized throughput). NODE 1 armed at 7381 ms and ended at 8430 ms. No comparison of timestamps across independent clocks is required.

PASS for the physical DTN session only. Stage 4 overall PARTIAL until UART1/SQLite physical integration. Reported RSSI 0 to -2 dBm, SNR +12 to +14 dB, including zero raw RSSI values; RF level measurement is not validated. Do not use these for link budget or ADR conclusions. Multiple SPI/timing changes preceded success, so root cause was not isolated. Do not repeat the physical gate unnecessarily. Preserve 41a5322 as the tested baseline; later protocol changes need separate regression. Custody remains disabled, no security or long-range claims.
