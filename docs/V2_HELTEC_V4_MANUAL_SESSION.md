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
