#!/usr/bin/env python3
"""Fail if a built firmware contains host arming symbols or compilation flags."""
import json
import pathlib
import re
import subprocess
import sys

if len(sys.argv) != 3:
    raise SystemExit('usage: audit_firmware.py BUILD_DIR XTENSA_NM')
build = pathlib.Path(sys.argv[1])
repo_root = pathlib.Path(__file__).resolve().parent.parent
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
diagnostic = 'CONFIG_LTV_SPI_DIAGNOSTIC=y' in cfg
queue_session = 'CONFIG_LTV_MANUAL_DTN_QUEUE_SESSION=y' in cfg
if diagnostic:
    assert not manual
    assert 'ltv_spi_diagnostic_run' in result.stdout
    for symbol in ('ltv_manual_ping_run', 'ra02_radio_probe',
                   'ra02_radio_start_receive', 'ra02_radio_stage_tx_fifo'):
        assert symbol not in result.stdout
else:
    assert 'ltv_spi_diagnostic_run' not in result.stdout
if manual:
    assert 'ra02_radio_manual_tx_begin' in result.stdout
    assert 'ra02_radio_manual_tx_stop' in result.stdout
else:
    assert 'ra02_radio_manual_tx_begin' not in result.stdout
    assert 'ra02_radio_manual_tx_stop' not in result.stdout
if queue_session:
    assert manual
    capacity = re.search(r'^CONFIG_LTV_MANUAL_DTN_QUEUE_CAPACITY=(\d+)$', cfg,
                         re.MULTILINE)
    assert capacity and 1 <= int(capacity.group(1)) <= 4
    assert 'ltv_manual_dtn_queue_run' in result.stdout
    assert 'ltv_manual_send_one_packet' in result.stdout
    assert 'ltv_dtn_queue_nvs_open' in result.stdout
    assert 'ltv_dtn_queue_persistence_open' in result.stdout
    assert 'ltv_dtn_queue_persistence_mark_acked_durable' in result.stdout
    assert 'ltv_link_session_init_data_durable_ack' in result.stdout
    assert 'ltv_dtn_queue_snapshot_decode' in result.stdout
    assert 'nvs_flash_init' in result.stdout
    assert 'nvs_set_blob' in result.stdout
    assert 'nvs_commit' in result.stdout
    node_id = re.search(r'^CONFIG_LTV_NODE_ID=(\d+)$', cfg, re.MULTILINE)
    assert node_id
    if int(node_id.group(1)) == 2:
        assert 'ltv_dtn_queue_nvs_open_named' in result.stdout
        assert 'ltv_dtn_queue_persistence_import_received' in result.stdout
        assert 'ltv_link_session_storage_complete' in result.stdout
    nvs_backend = (repo_root / 'components/dtn_queue_nvs/dtn_queue_nvs.c').read_text()
    assert 'nvs_flash_erase' not in nvs_backend
else:
    assert 'ltv_manual_dtn_queue_run' not in result.stdout
    assert 'ltv_dtn_queue_nvs_open' not in result.stdout
print(f'PASS: {build}: esp32/4MB; manual_RF={manual}; SPI_diagnostic={diagnostic}; '
      f'queue_session={queue_session}; conditional NVS persistence; no host simulation symbols')
