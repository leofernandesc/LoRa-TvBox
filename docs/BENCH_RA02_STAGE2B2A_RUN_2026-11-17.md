# Relatório de execução — Etapa 2B.2A — 17/11/2026

## Resultado

Os dois firmwares RX-only compilaram, foram gravados e executaram a janela de escuta de aproximadamente 10 segundos. Em ambos: `RegVersion=0x12`, entrada em LoRa standby `0x89`, perfil RX reportado como 433,920 MHz / BW125 / SF7 / CR4/5 / CRC ON, entrada em RX continuous `0x8D`, retorno a standby e `radio_error=0`.

Ambas as placas terminaram com zero quadros válidos e zero outros eventos RX. Isso era esperado: não havia transmissor ativo e TX continuou desabilitado. **O caminho físico de leitura FIFO e interpretação de um quadro não foi exercitado**, porque nenhuma IRQ `RxDone` ocorreu. O teste físico comprova a configuração/escuta e a estabilidade da janela RX; codec, classificação e métricas foram validados no host.

## Repositório e ambiente

- Repositório: `leofernandesc/LoRa-TvBox`.
- Branch: `feature/ra02-esp32-bench`.
- Commit de origem: `aaa50426b4e32c4aff69d199f4fe1673802bad1e`.
- O checkout local estava em `b960c877`; foi atualizado por fast-forward somente na branch de bancada. A `main` permaneceu em `90f2c73ca8e5cd4bb5a0f4751765d5701086c6b4`.
- O diretório local `.config/` e `stash@{0}` foram preservados.
- ESP-IDF `v5.5.6` em `$HOME/.espressif/v5.5.6/esp-idf`; ferramentas em `$HOME/.espressif/lora-v5.5.6`.
- Target `esp32`; compilador Xtensa 14.2.0; Python 3.12.3; esptool.py 4.13.0.

## Testes host

`./tools/test_host.sh` passou nos quatro grupos:

```text
PASS: SX127x SPI framing and fail-closed LoRa standby/RX policy
PASS: constrained SX1278 RX profile / FRF / register whitelist
PASS: experimental link codec, bounds, vectors, peer and sequence tracking
PASS: SX1278 RxDone/CRC/length classification and LF RSSI/SNR math
```

Os testes host cobrem codificação/decodificação, limites, classificação de IRQ/CRC, sequência e conversões q4. Eles não emulam a transação SPI do FIFO no rádio.

## Builds

Foram usados diretórios `build/` e arquivos `sdkconfig` separados:

| Nó | Perfil / ID | Defaults | Build | Target / flash | Resultado |
|---|---|---|---|---|---|
| NODE_A / ESP32-WROOM-32D | NODE_A / 1 | `sdkconfig.bench-node-a.defaults` | `build/stage2b2a-node-a-4mb/` | `esp32` / 4 MB | PASS, `1034/1034` |
| NODE_B / ESP32 DevKit V1 | NODE_B / 2 | `sdkconfig.bench-node-b.defaults` | `build/stage2b2a-node-b-4mb/` | `esp32` / 4 MB | PASS, `1034/1034` |

Cada binário de aplicação tem `0x314f0` bytes; a partição mínima de app é 1 MiB e ficou 81% livre. Não houve erro de compilação. O CMake emitiu a observação não fatal de que `components/esp_blockdev` dentro da instalação do SDK não contém `CMakeLists.txt`; o componente não foi incluído e os dois builds terminaram normalmente.

## Portas e gravações

Antes de gravar, `/dev/serial/by-path/` mostrou novamente os dois conversores CP2102. Os descritores seriais USB são iguais, então a identificação física usou os caminhos previamente associados às placas:

| Nó | Placa | Caminho físico usado | Destino atual |
|---|---|---|---|
| NODE_A / ID 1 | ESP32-WROOM-32D | `pci-0000:00:14.0-usb-0:4:1.0-port0` | `/dev/ttyUSB1` |
| NODE_B / ID 2 | ESP32 DevKit V1 | `pci-0000:00:14.0-usb-0:1:1.0-port0` | `/dev/ttyUSB0` |

O esptool reconheceu ambos como `ESP32-D0WD-V3`, revisão 3.1. As duas gravações foram concluídas com hashes de bootloader, aplicação e tabela de partições verificados. Foram escritos somente bootloader (`0x1000`), app (`0x10000`) e partições (`0x8000`); não houve apagamento integral nem alteração de eFuses.

| Nó gravado | Resultado |
|---|---|
| NODE_A / WROOM | PASS; hash verificado; reset via RTS |
| NODE_B / DevKit V1 | PASS; hash verificado; reset via RTS |

## Logs e estatísticas RX

Os logs seriais mostram `RegVersion(0x42)=0x12`, `RegOpMode(0x01)=0x89` antes do perfil e `0x8D` após a entrada em RX contínuo. A função de configuração retorna sucesso somente após escrever e ler de volta cada registrador RX permitido. Não são emitidos valores individuais dos registradores no log; `RX profile OK` indica que todas as comparações passaram.

| Contador final | NODE_A / WROOM | NODE_B / DevKit |
|---|---:|---:|
| `accepted` | 0 | 0 |
| `duplicate_or_old` | 0 | 0 |
| `skipped_estimate` | 0 | 0 |
| `CRC_fail` | 0 | 0 |
| `bad_length` | 0 | 0 |
| `malformed` | 0 | 0 |
| `unexpected_peer` | 0 | 0 |
| `timeout` | 0 | 0 |
| `radio_error` | 0 | 0 |

Cada log contém o boot, dez mensagens de progresso (`1/10` a `10/10`), `RX stopped: LoRa standby restored`, o resumo acima e o encerramento normal de `app_main`:

- [Log serial completo — NODE_A / WROOM](bench-runs/2026-11-17/monitor-node-a-stage2b2a.log)
- [Log serial completo — NODE_B / DevKit](bench-runs/2026-11-17/monitor-node-b-stage2b2a.log)

Foram removidas sequências ANSI e linhas de simbolização executadas no host; o fluxo UART do dispositivo foi mantido. Não houve transmissão, pacote simulado ou log de payload.

## Revisão do RX e TX bloqueado

- `RxDone` e `PayloadCrcError` são tratados antes de acessar FIFO; `RegRxNbBytes` só é lido para `RxDone` sem erro CRC.
- O comprimento deve estar entre 1 e 64 bytes e não pode exceder a capacidade do buffer, antes da leitura de FIFO.
- `RegFifoRxCurrentAddr` é lido e copiado para `RegFifoAddrPtr`, com readback do ponteiro.
- A FIFO é lida em blocos limitados a 16 bytes úteis (17 bytes SPI incluindo endereço), com `max_transfer_sz=24`, sem DMA e sem alocação dinâmica por transação.
- Apenas flags RX selecionadas (`0xF0`) são limpas por W1C. Um `TxDone` inesperado gera erro e encerra a janela.
- Em erro durante polling, o chamador encerra a escuta e tenta standby; se a primeira tentativa falhar, `deinit` tenta novamente antes de liberar SPI.
- Auditoria de código: não há modo TX `0x8B`, escrita de `RegPaConfig` (`0x09`), escrita de base/FIFO TX ou API de transmissão. O encoder experimental só serializa dados; não possui ligação ao rádio.

A mensagem de erro da aplicação foi ajustada de “RX poll SPI failure” para “RX poll failed”, pois o poll também retorna erro para um IRQ `TxDone` inesperado, não apenas para falha SPI. O driver já registra o IRQ inesperado. Essa correção altera diagnóstico, não o estado de rádio.

O `spi_device_polling_transmit()` usado pelo driver, a transação full-duplex e a configuração do bus foram conferidos contra a [documentação oficial do ESP-IDF v5.5.6 para ESP32](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/peripherals/spi_master.html); a compilação real também foi feita no SDK v5.5.6 instalado.

## Conclusão e limite da evidência

**Infraestrutura de recepção em placa: SIM**, nos dois dispositivos, incluindo probe SPI, perfil de rádio, entrada RX contínua por 10 segundos, polling de IRQ, retorno a standby e encerramento normal.

**Recepção de pacotes LoRa reais: NÃO ocorreu nesta execução.** Os contadores zero são esperados sem transmissor. Portanto, a interpretação de um quadro recebido e a leitura física da FIFO ainda precisam de um ensaio futuro com transmissor autorizado; esta execução não valida enlace nem dados de pacote no rádio.
