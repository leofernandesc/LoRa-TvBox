#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="$(mktemp)"
trap 'rm -f "$BIN"' EXIT
FLAGS=()
if [[ "${SANITIZE:-0}" == 1 ]]; then
  FLAGS=(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie)
fi

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/ra02_radio/include" \
  "$ROOT/components/ra02_radio/ra02_wire.c" \
  "$ROOT/tests/host/test_ra02_wire.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/ra02_radio/include" \
  "$ROOT/components/ra02_radio/ra02_rx_profile.c" \
  "$ROOT/tests/host/test_ra02_rx_profile.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/link_packet/include" \
  "$ROOT/components/link_packet/link_packet.c" \
  "$ROOT/tests/host/test_link_packet.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/link_packet/include" \
  -I "$ROOT/components/link_transport/include" \
  "$ROOT/components/link_packet/link_packet.c" \
  "$ROOT/components/link_transport/link_session.c" \
  "$ROOT/tests/host/test_link_session.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/link_packet/include" \
  -I "$ROOT/components/link_transport/include" \
  "$ROOT/components/link_packet/link_packet.c" \
  "$ROOT/components/link_transport/link_session.c" \
  "$ROOT/tests/host/test_data_ack_session.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/link_packet/include" \
  -I "$ROOT/components/link_transport/include" \
  "$ROOT/components/link_packet/link_packet.c" \
  "$ROOT/components/link_transport/link_session.c" \
  "$ROOT/tests/host/test_data_durable_ack_session.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/link_packet/include" \
  -I "$ROOT/components/dtn_queue/include" \
  "$ROOT/components/dtn_queue/dtn_queue.c" \
  "$ROOT/tests/host/test_dtn_queue.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/link_packet/include" \
  -I "$ROOT/components/link_transport/include" \
  -I "$ROOT/components/dtn_queue/include" \
  "$ROOT/components/link_packet/link_packet.c" \
  "$ROOT/components/link_transport/link_session.c" \
  "$ROOT/components/dtn_queue/dtn_queue.c" \
  "$ROOT/tests/host/test_dtn_queue_data_ack.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/link_packet/include" \
  -I "$ROOT/components/dtn_queue/include" \
  -I "$ROOT/components/dtn_queue_persistence/include" \
  "$ROOT/components/dtn_queue/dtn_queue.c" \
  "$ROOT/components/dtn_queue_persistence/dtn_queue_snapshot.c" \
  "$ROOT/components/dtn_queue_persistence/dtn_queue_persistence.c" \
  "$ROOT/tests/host/test_dtn_queue_persistence.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/link_packet/include" \
  -I "$ROOT/components/link_transport/include" \
  -I "$ROOT/components/dtn_queue/include" \
  -I "$ROOT/components/dtn_queue_persistence/include" \
  "$ROOT/components/link_packet/link_packet.c" \
  "$ROOT/components/link_transport/link_session.c" \
  "$ROOT/components/dtn_queue/dtn_queue.c" \
  "$ROOT/components/dtn_queue_persistence/dtn_queue_snapshot.c" \
  "$ROOT/components/dtn_queue_persistence/dtn_queue_persistence.c" \
  "$ROOT/tests/host/test_durable_inbox_session.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/ra02_radio/include" \
  "$ROOT/components/ra02_radio/ra02_rx_frame.c" \
  "$ROOT/tests/host/test_ra02_rx_frame.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/link_packet/include" \
  "$ROOT/components/link_packet/link_packet.c" \
  "$ROOT/components/link_packet/bench_tx_plan.c" \
  "$ROOT/tests/host/test_bench_tx_plan.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/ra02_radio/include" \
  "$ROOT/components/ra02_radio/ra02_tx_stage.c" \
  "$ROOT/tests/host/test_ra02_tx_stage.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/ra02_radio/include" \
  "$ROOT/components/ra02_radio/ra02_manual_tx.c" \
  "$ROOT/tests/host/test_ra02_manual_tx.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -DLTV_BENCH_HOST_TX_SIM_ONLY \
  -I "$ROOT/components/link_packet/include" \
  "$ROOT/components/link_packet/link_packet.c" \
  "$ROOT/components/link_packet/bench_tx_plan.c" \
  "$ROOT/components/link_packet/bench_tx_fsm.c" \
  "$ROOT/tests/host/test_bench_tx_fsm.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/link_packet/include" \
  "$ROOT/components/link_packet/bench_rf_gate.c" \
  "$ROOT/tests/host/test_bench_rf_gate.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -DLTV_BENCH_HOST_TX_SIM_ONLY \
  -I "$ROOT/components/link_packet/include" -I "$ROOT/components/link_transport/include" \
  "$ROOT/components/link_packet/link_packet.c" "$ROOT/components/link_packet/bench_tx_plan.c" \
  "$ROOT/components/link_packet/bench_tx_fsm.c" \
  "$ROOT/components/link_transport/tx_unavailable.c" "$ROOT/components/link_transport/host_link.c" \
  "$ROOT/tests/host/test_link_transport.c" -o "$BIN"
"$BIN"

"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -DLTV_BENCH_HOST_TX_SIM_ONLY \
  -I "$ROOT/components/link_packet/include" -I "$ROOT/components/link_transport/include" \
  "$ROOT/components/link_packet/link_packet.c" "$ROOT/components/link_packet/bench_tx_plan.c" \
  "$ROOT/components/link_packet/bench_tx_fsm.c" \
  "$ROOT/components/link_transport/tx_unavailable.c" "$ROOT/components/link_transport/host_link.c" \
  "$ROOT/tests/host/test_link_e2e.c" -o "$BIN"
"$BIN"

# Stage 2B.2F: production RX bridge tested on host with deterministic
# SX1278 poll results; no ESP-IDF, GPIO, SPI or TX entrypoint involved.
"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/link_packet/include" \
  -I "$ROOT/components/link_transport/include" \
  -I "$ROOT/components/ra02_radio/include" \
  "$ROOT/components/link_packet/link_packet.c" \
  "$ROOT/components/link_transport/rx_ingress.c" \
  "$ROOT/components/ra02_radio/ra02_rx_adapter.c" \
  "$ROOT/tests/host/test_ra02_link_rx_bridge.c" -o "$BIN"
"$BIN"

# Stage 2B.2G: model SX1278 FIFO/IRQ/DIO0/standby sequence entirely in host
# registers. The source is excluded from both ESP-IDF components.
"${CC:-cc}" "${FLAGS[@]}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -DLTV_BENCH_HOST_TX_SIM_ONLY \
  -I "$ROOT/components/link_packet/include" \
  -I "$ROOT/components/link_transport/include" \
  -I "$ROOT/components/ra02_radio/include" \
  "$ROOT/components/link_packet/link_packet.c" \
  "$ROOT/components/link_packet/bench_tx_plan.c" \
  "$ROOT/components/link_packet/bench_tx_fsm.c" \
  "$ROOT/components/link_transport/host_link.c" \
  "$ROOT/components/ra02_radio/ra02_tx_shadow.c" \
  "$ROOT/tests/host/test_ra02_tx_shadow.c" -o "$BIN"
"$BIN"

# Verify production compilation excludes simulation entrypoints and rejects
# attempts to combine the host-only opt-in with an ESP-IDF build.
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/link_packet/include" \
  -c "$ROOT/components/link_packet/bench_tx_fsm.c" -o "$BIN"
if nm -g "$BIN" | grep -q 'ltv_bench_tx_fsm_sim_'; then
  echo 'FAIL: production object exports simulation entrypoints' >&2; exit 1
fi
if "${CC:-cc}" -std=c11 -DESP_PLATFORM -DLTV_BENCH_HOST_TX_SIM_ONLY \
  -I "$ROOT/components/link_packet/include" \
  -c "$ROOT/components/link_packet/bench_tx_fsm.c" -o "$BIN" 2>/dev/null; then
  echo 'FAIL: ESP_PLATFORM accepted host simulation opt-in' >&2; exit 1
fi
if "${CC:-cc}" -std=c11 -I "$ROOT/components/link_packet/include" \
  -I "$ROOT/components/link_transport/include" \
  -I "$ROOT/components/ra02_radio/include" \
  -c "$ROOT/components/ra02_radio/ra02_tx_shadow.c" -o "$BIN" 2>/dev/null; then
  echo 'FAIL: TX shadow compiled without the host-only opt-in' >&2; exit 1
fi
echo 'PASS: production symbol exclusion and embedded simulation compile guard'
