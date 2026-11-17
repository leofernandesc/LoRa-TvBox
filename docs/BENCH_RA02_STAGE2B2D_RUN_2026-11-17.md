# Etapa 2B.2D — relatório de validação

**Data:** 17/11/2026 · **Branch:** `feature/ra02-esp32-bench` · **Base da execução:** `d174f119f413c6391888df49217a1ddabbd98a71`

## Resultado

A FSM offline passou nos sete grupos de testes host. Os dois firmwares ESP-IDF foram compilados e gravados nas placas correspondentes. Nos dois nós, a FSM embarcada permaneceu em `LTV_TX_LOCKED`, o rádio respondeu ao diagnóstico SPI, completou dez segundos em RX, retornou a standby e manteve a validação física do staging da FIFO TX de 15 bytes. **Não houve transmissão RF, TxDone físico ou teste de enlace.**

## Ambiente, Git e configuração

- ESP-IDF v5.5.6 em `$HOME/.espressif/v5.5.6/esp-idf`, ferramentas em `$HOME/.espressif/lora-v5.5.6`, target `esp32`; compilador Xtensa GCC 14.2.0.
- Branch atualizada por fast-forward para o commit base esperado. `.config/` e `stash@{0}` foram preservados; não houve alteração ou merge em `main`.
- NODE_A usa `sdkconfig.bench-node-a.defaults`, ID 1, target `esp32`, flash 4 MB e `build/stage2b2d-node-a-4mb`.
- NODE_B usa `sdkconfig.bench-node-b.defaults`, ID 2, target `esp32`, flash 4 MB e `build/stage2b2d-node-b-4mb`.

## Testes e auditoria

`./tools/test_host.sh`: **7/7 grupos PASS** — SPI/modos seguros; perfil RX e registradores permitidos; codec/limites/sequência; IRQ/CRC/RSSI/SNR; plano dry-run/airtime/vetores PING; guardas e staging da FIFO; FSM host (LOCKED inicial, início e emissão simulados, intervalo mínimo, TxDone, timeout sem retry, aborto e wrap de `millis`). A simulação exerce apenas a FSM em C; ela não chama SPI nem driver de rádio.

`bench_tx_fsm.c` também foi compilado isoladamente com GCC, sem `LTV_BENCH_HOST_TX_SIM_ONLY`; `nm` confirmou ausência de `ltv_bench_tx_fsm_sim_begin` e `ltv_bench_tx_fsm_sim_issue`. Nos ELFs NODE_A e NODE_B, os mesmos símbolos estão ausentes e os comandos de compilação não definem a macro host. A revisão de `components/` e `main/` não encontrou escrita de PA/`RegPaConfig`, `RegPaDac` ou entrada no modo LoRa TX `0x8B`. A FSM embarcada só é inicializada, consultada e registrada como LOCKED.

## Builds

| Nó | Resultado | Binário | Partição app livre |
|---|---|---:|---:|
| NODE_A / WROOM-32D / ID 1 | PASS, 1037/1037 alvos | `0x31fc0` bytes | 80% |
| NODE_B / DevKit V1 / ID 2 | PASS, 1037/1037 alvos | `0x31fc0` bytes | 80% |

Ambos usaram ESP-IDF v5.5.6 e flash de 4 MB. O CMake emitiu o aviso não fatal de que `$IDF_PATH/components/esp_blockdev` não contém `CMakeLists.txt`; isso não impediu os builds. Não foi necessária correção de código.

## Portas físicas e gravações

Foram reconferidos os dois adaptadores CP2102 em `/dev/serial/by-path/`; não havia outro adaptador serial ESP conectado. `esptool` identificou ESP32-D0WD-V3 rev. 3.1 nos dois caminhos. O mapeamento de bancada foi mantido:

| Perfil | Placa | Caminho | Resultado |
|---|---|---|---|
| NODE_A / ID 1 | ESP32-WROOM-32D | `pci-0000:00:14.0-usb-0:4:1.0-port0` (`ttyUSB1`) | Flash PASS, hashes verificados |
| NODE_B / ID 2 | ESP32 DevKit V1 | `pci-0000:00:14.0-usb-0:1:1.0-port0` (`ttyUSB0`) | Flash PASS, hashes verificados |

O `idf.py flash` gravou bootloader, aplicação e tabela de partições em seus offsets normais. Não foi executado `erase_flash` integral nem houve alteração de eFuse.

## Logs físicos

As capturas a 115200 baud incluem o banner ROM de reset, o boot ESP-IDF e a execução completa de cada aplicação:

- [NODE_A / WROOM-32D](bench-runs/2026-11-17/monitor-node-a-stage2b2d.log)
- [NODE_B / DevKit V1](bench-runs/2026-11-17/monitor-node-b-stage2b2d.log)

Os dois logs confirmam:

```text
RF TX DISABLED
TX LOCKED (DRY RUN): frames=3 frame_bytes=15 spacing=2000ms nominal_toa_each=46336us total=139008us
TX FSM LOCKED (NO RF): planned=3 issued=0 completed=0
RA-02 SPI probe OK: RegVersion(0x42)=0x12
LoRa standby OK: RegOpMode(0x01)=0x89
RX continuous OK: RegOpMode(0x01)=0x8D
RX stopped: LoRa standby restored
TX FIFO STAGED (NO RF): bytes=15 readback=PASS standby=0x89
```

A janela RX durou aproximadamente 10 s. Em cada nó o resumo registrou `accepted=0`, `CRC_fail=0` e `radio_error=0`; nenhum pacote real foi recebido durante o teste.

## Critérios finais

- **FSM simulada:** PASS nos testes host; nenhuma simulação foi armada no firmware.
- **FSM embarcada bloqueada:** SIM, `planned=3 issued=0 completed=0` em ambos.
- **FIFO TX e RX de infraestrutura em hardware:** PASS — 15 bytes gravados/lidos e comparados; RX contínuo funcionou e o rádio voltou a standby.
- **Recepção real de pacote / FIFO RX:** NÃO TESTADA; não houve quadro para acionar leitura de payload.
- **Transmissão RF:** NÃO REALIZADA.
- **Enlace entre nós:** NÃO TESTADO.

A [revisão do gate RF](BENCH_RA02_STAGE2B2_RF_GATE.md) continua pendente antes de qualquer implementação de emissão real.
