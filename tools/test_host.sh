#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="$(mktemp)"
trap 'rm -f "$BIN"' EXIT

"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/ra02_radio/include" \
  "$ROOT/components/ra02_radio/ra02_wire.c" \
  "$ROOT/tests/host/test_ra02_wire.c" -o "$BIN"
"$BIN"

"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pedantic \
  -I "$ROOT/components/ra02_radio/include" \
  "$ROOT/components/ra02_radio/ra02_rx_profile.c" \
  "$ROOT/tests/host/test_ra02_rx_profile.c" -o "$BIN"
"$BIN"
