# Relatório de validação — Etapa 2B.2B

**Data:** 17/11/2026 · **Branch:** `feature/ra02-esp32-bench` · **Commit base:** `99c8fd9c13f89a4214adf24ac39ad53a93689822` · **SDK:** ESP-IDF v5.5.6, target `esp32`
**Resultado:** dry-run TX aprovado; janela de recepção executada nas duas placas; nenhum pacote real recebido e nenhuma transmissão RF realizada.

## Escopo e segurança

Esta execução validou a preparação offline de um plano de quadros PING e preservou o funcionamento RX-only anterior. A configuração permanece em 433,920 MHz, BW125, SF7, CR4/5 e CRC ligado. **O plano não foi transmitido.** Não foi implementado nem acionado agendamento de TX, comando de TX, escrita de potência PA ou escrita da FIFO para transmissão. O gate de revisão RF permanece aberto.

A integração revisada é: `bench_tx_plan.c` prepara contagem, intervalos, airtime e quadros determinísticos em memória; `link_packet.c` serializa o vetor PING; `app_main.c` imprime `TX DISABLED`/`TX LOCKED (DRY RUN)`, verifica o tamanho de um quadro de amostra e então executa a janela RX preexistente. O número de quadros e o intervalo não são usados para agendar transmissões. A política de modos do driver continua limitada a sleep, LoRa standby e RX contínuo.

## Ambiente e Git

- Branch de trabalho sincronizada com `origin/feature/ra02-esp32-bench` no commit esperado `99c8fd9c13f89a4214adf24ac39ad53a93689822` antes da execução.
- A branch `main` permaneceu em `90f2c73ca8e5cd4bb5a0f4751765d5701086c6b4`; não houve merge.
- `.config/` permaneceu não rastreado e preservado. O stash `stash@{0}` existente foi mantido.
- ESP-IDF ativado de `$HOME/.espressif/v5.5.6/esp-idf`, com ferramentas em `$HOME/.espressif/lora-v5.5.6`; `idf.py --version` confirmou v5.5.6.
- Compilador Xtensa usado: GCC 14.2.0. Target dos dois perfis: `esp32`; flash configurada em 4 MB.

## Testes host

`./tools/test_host.sh` terminou com sucesso: **5/5 grupos PASS**.

1. Enquadramento SPI e política fail-closed de standby/RX do SX127x.
2. Perfil RX SX1278 restrito, FRF e lista de registradores permitidos.
3. Codec experimental, limites, vetores, vizinhos e sequência.
4. Classificação RxDone/CRC/tamanho e cálculo RSSI/SNR.
5. Plano dry-run TX, airtime, limites e vetores PING determinísticos.

## Builds

Builds independentes, cada um usando seu arquivo defaults e `sdkconfig` próprio:

| Dispositivo | Papel / ID | Defaults | Diretório de build | Resultado |
|---|---|---|---|---|
| ESP32-WROOM-32D | NODE_A / 1 | `sdkconfig.bench-node-a.defaults` | `build/stage2b2b-node-a-4mb` | PASS; 1035/1035 alvos; binário `0x31880` bytes; 81% da partição de app livre |
| ESP32 DevKit V1 | NODE_B / 2 | `sdkconfig.bench-node-b.defaults` | `build/stage2b2b-node-b-4mb` | PASS; 1035/1035 alvos; binário `0x31880` bytes; 81% da partição de app livre |

Ambos usaram ESP-IDF v5.5.6, target `esp32` e flash de 4 MB. O CMake emitiu um aviso não fatal sobre ausência de `CMakeLists.txt` em `components/esp_blockdev`; os builds concluíram normalmente, sem erro de compilação. Não houve correção de código nesta validação.

## Identificação USB e gravações

Os caminhos físicos `/dev/serial/by-path/` foram conferidos antes de gravar. Foram encontrados somente os dois adaptadores CP2102 da bancada; os chips identificados durante a gravação foram ESP32-D0WD-V3 rev. 3.1.

| Perfil gravado | Placa confirmada | Caminho físico | Porta na execução | Resultado |
|---|---|---|---|---|
| NODE_A / ID 1 | ESP32-WROOM-32D | `pci-0000:00:14.0-usb-0:4:1.0-port0` | `/dev/ttyUSB1` | PASS; esptool verificou hashes de bootloader, tabela de partições e app |
| NODE_B / ID 2 | ESP32 DevKit V1 | `pci-0000:00:14.0-usb-0:1:1.0-port0` | `/dev/ttyUSB0` | PASS; esptool verificou hashes de bootloader, tabela de partições e app |

Não foi executado `erase_flash` nem alteração de eFuse. Os arquivos binários foram gravados somente nos endereços normais das partições da aplicação e bootloader.

## Observações seriais

Capturas integrais da inicialização do firmware e da janela de escuta:

- [NODE_A / WROOM-32D](bench-runs/2026-11-17/monitor-node-a-stage2b2b.log)
- [NODE_B / DevKit V1](bench-runs/2026-11-17/monitor-node-b-stage2b2b.log)

Nos dois nós, os logs confirmaram:

```text
TX DISABLED: link frame encoder is host-testable; no TX/PA firmware API
TX LOCKED (DRY RUN): frames=3 frame_bytes=15 spacing=2000ms nominal_toa_each=46336us total=139008us
RA-02 SPI probe OK: RegVersion(0x42)=0x12
LoRa standby OK: RegOpMode(0x01)=0x89
RX profile OK: center=433920000 Hz, BW=125k SF7 CR4/5 CRC=ON
RX continuous OK: RegOpMode(0x01)=0x8D; TX DISABLED
RX stopped: LoRa standby restored
```

Cada nó relatou a janela `1/10` até `10/10 s`, sem eventos de RX. O resumo em ambos foi `accepted=0`, `duplicate_or_old=0`, `skipped_estimate=0`, `CRC_fail=0`, `bad_length=0`, `malformed=0`, `unexpected_peer=0`, `timeout=0` e `radio_error=0`; a aplicação retornou normalmente.

Na primeira tentativa de captura NODE_A, o padrão `TX LOCKED (DRY RUN)` foi passado como expressão regular ao `expect`; os parênteses foram interpretados pelo padrão e a espera expirou depois de os logs do firmware já terem aparecido. O monitor foi repetido com a expressão simples `TX LOCKED`, sem regravar a placa, e capturou a janela completa. A tentativa inicial foi um problema do padrão de captura, não do firmware.

## Conclusão por tipo de validação

- **Preparação offline do transmissor:** PASS. Três quadros de 15 bytes e o airtime nominal de 46.336 µs por quadro foram planejados em memória. O intervalo de 2000 ms é apenas um campo do plano; nenhum temporizador de transmissão foi iniciado.
- **Infraestrutura do receptor em hardware:** PASS nos dois nós. SPI respondeu `0x12`, o perfil RX foi verificado, cada rádio ficou dez segundos em RX contínuo (`0x8D`) e voltou a standby (`0x89`).
- **Recepção de pacote real / FIFO:** não testada nesta execução; nenhum pacote chegou durante a janela e não houve leitura de FIFO disparada por RxDone.
- **Transmissão RF real:** não realizada. Não houve emissão, teste de enlace nem alteração do gate RF.

O resultado valida a preparação dry-run e a inicialização/execução temporal do receptor. Não comprova enlace entre os nós, recepção de payload nem comportamento RF irradiado.
