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
