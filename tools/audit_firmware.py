#!/usr/bin/env python3
"""Fail if a built firmware contains host arming symbols or compilation flags."""
import json
import pathlib
import subprocess
import sys

if len(sys.argv) != 3:
    raise SystemExit('usage: audit_firmware.py BUILD_DIR XTENSA_NM')
build = pathlib.Path(sys.argv[1])
commands = json.loads((build / 'compile_commands.json').read_text())
assert not any('LTV_BENCH_HOST_TX_SIM_ONLY' in c['command'] for c in commands)
result = subprocess.run([sys.argv[2], '-g', str(build / 'lora_tvbox_ra02_bench.elf')],
                        check=True, capture_output=True, text=True)
assert 'ltv_bench_tx_fsm_sim_' not in result.stdout
assert 'ltv_sim_' not in result.stdout
assert 'ra02_tx_shadow_' not in result.stdout
cfg = (build / 'sdkconfig').read_text()
assert 'CONFIG_IDF_TARGET="esp32"' in cfg
assert 'CONFIG_ESPTOOLPY_FLASHSIZE="4MB"' in cfg
manual = 'CONFIG_LTV_MANUAL_RF_PING=y' in cfg
if manual:
    assert 'ra02_radio_manual_tx_begin' in result.stdout
    assert 'ra02_radio_manual_tx_stop' in result.stdout
else:
    assert 'ra02_radio_manual_tx_begin' not in result.stdout
    assert 'ra02_radio_manual_tx_stop' not in result.stdout
print(f'PASS: {build}: esp32/4MB; manual_RF={manual}; no host simulation symbols')
