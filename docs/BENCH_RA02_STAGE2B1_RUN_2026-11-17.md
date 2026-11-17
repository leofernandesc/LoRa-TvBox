# Relatório de validação — Etapa 2B.1 — 17/11/2026

## Escopo e resultado

Validação do perfil de recepção LoRa RX-only do SX1278/RA-02 nos dois nós da bancada. **Ambos passaram:** leram `RegVersion=0x12`, verificaram LoRa standby (`RegOpMode=0x89`), aplicaram e conferiram o perfil RX de 433,920 MHz, entraram em RX contínuo (`0x8D`), fizeram cinco leituras de status e retornaram a standby. O firmware não possui caminho de transmissão ou configuração de PA.

Este resultado valida a configuração digital do receptor e as transições observadas por SPI. Não houve transmissão de pacote, validação de recepção útil, teste de enlace entre os nós, leitura de payload ou medição de RF.

## Repositório e ambiente

- Repositório: `leofernandesc/LoRa-TvBox`.
- Branch: `feature/ra02-esp32-bench`.
- Commit esperado e remoto antes da execução: `c103bf6a0297bf926a3e3f0987a20dc2e272fe45`.
- O checkout local estava em um commit anterior da mesma branch; foi atualizado por fast-forward somente após confirmar que o commit esperado era descendente. `main` não foi modificada nem mesclada.
- O diretório local `.config/` e o stash preexistente foram preservados.
- ESP-IDF `v5.5.6`, em `$HOME/.espressif/v5.5.6/esp-idf`; ferramentas isoladas em `$HOME/.espressif/lora-v5.5.6`.
- Target: `esp32`; Python 3.12.3; compilador Xtensa ESP-ELF 14.2.0; esptool.py 4.13.0.

## Testes host e builds

`./tools/test_host.sh` passou:

```text
PASS: SX127x SPI framing and fail-closed LoRa standby/RX policy
PASS: constrained SX1278 RX profile / FRF / register whitelist
```

Os perfis usaram diretórios e `sdkconfig` separados:

| Perfil | Placa | Defaults | Build e sdkconfig | Target / papel / ID | Flash | Resultado |
|---|---|---|---|---|---|---|
| NODE_A | ESP32-WROOM-32D | `sdkconfig.bench-node-a.defaults` | `build/stage2b1-node-a-4mb/` | `esp32` / NODE_A / 1 | 4 MB | PASS |
| NODE_B | ESP32 DevKit V1 | `sdkconfig.bench-node-b.defaults` | `build/stage2b1-node-b-4mb/` | `esp32` / NODE_B / 2 | 4 MB | PASS |

Os dois bins de aplicação têm `0x30e20` bytes; a menor partição de aplicação é 1 MiB, com 81% livre. O NODE_A teve uma primeira execução encerrada pelo sinal 15 após gerar o bootloader, sem erro de compilação visível; o build incremental no mesmo diretório terminou com `Project build complete`. O NODE_B completou o build limpo (`1031/1031`) sem erro. Ambos os `sdkconfig` efetivos confirmam target `esp32`, papel, ID e flash `4MB`.

O CMake reportou que o diretório `components/esp_blockdev` do SDK instalado não contém `CMakeLists.txt` e, por isso, não adicionou esse componente. A mensagem foi não fatal; os dois builds foram concluídos.

O boot informa a versão de aplicação `c103bf6-dirty`, pois a árvore continha a correção de segurança descrita abaixo durante a compilação. As alterações posteriores no fonte foram apenas comentários; não houve mudança de comportamento nem novo flash depois da captura.

## Portas e gravações

Foram enumerados dois conversores CP210x com identificadores USB idênticos; o descritor USB, sozinho, não distingue os modelos. O mapeamento físico `by-path` confirmado anteriormente permaneceu estável e foi conferido novamente antes dos flashes:

| Nó | Placa associada ao caminho físico | Caminho `/dev/serial/by-path/` | Destino atual |
|---|---|---|---|
| NODE_A / ID 1 | ESP32-WROOM-32D | `pci-0000:00:14.0-usb-0:4:1.0-port0` | `/dev/ttyUSB1` |
| NODE_B / ID 2 | ESP32 DevKit V1 | `pci-0000:00:14.0-usb-0:1:1.0-port0` | `/dev/ttyUSB0` |

O esptool identificou ambos os chips como `ESP32-D0WD-V3`, revisão 3.1. As gravações foram concluídas com hash verificado nos três artefatos de cada nó: bootloader (`0x1000`), aplicação (`0x10000`) e tabela de partições (`0x8000`). Não houve apagamento integral da flash nem alteração de eFuses.

| Perfil gravado | Porta física | Resultado |
|---|---|---|
| NODE_A / ID 1 | WROOM, `usb-0:4`, `/dev/ttyUSB1` | PASS; hashes verificados; reset via RTS |
| NODE_B / ID 2 | DevKit, `usb-0:1`, `/dev/ttyUSB0` | PASS; hashes verificados; reset via RTS |

## Logs do firmware e registradores

Cada monitor serial iniciou um reset e capturou o boot completo. Ambos informaram ESP-IDF `v5.5.6`, target `esp32`, 4 MB de flash e o papel/ID esperado.

| Observação | NODE_A / WROOM | NODE_B / DevKit |
|---|---:|---:|
| `RegVersion (0x42)` | `0x12` | `0x12` |
| LoRa standby antes do perfil (`RegOpMode`) | `0x89` | `0x89` |
| Status inicial `IRQ / DIO_MAPPING1 / DIO0` | `0x00 / 0x00 / 0` | `0x00 / 0x00 / 0` |
| Perfil RX | `433920000 Hz`, BW125, SF7, CR4/5, CRC ON | `433920000 Hz`, BW125, SF7, CR4/5, CRC ON |
| RX contínuo (`RegOpMode`) | `0x8D` | `0x8D` |
| Cinco amostras `IRQ / DIO0` | `0x00 / 0` em todas | `0x00 / 0` em todas |
| Retorno a standby | log `RX stopped: LoRa standby restored` | log `RX stopped: LoRa standby restored` |
| TX | desabilitado | desabilitado |

O driver calcula FRF para 433,920 MHz (`0x6C 0x7A 0xE1`) e escreve cada registrador de configuração RX por uma lista permitida. Após cada escrita, lê o mesmo endereço e compara o valor; uma diferença gera erro e interrompe o fluxo. O log `RX profile OK` só é emitido depois de todas as comparações passarem. As transições para RX e de volta a standby também são confirmadas por leitura de `RegOpMode`.

Auditoria do código: os únicos valores permitidos para `RegOpMode` são FSK sleep `0x08`, LoRa sleep `0x88`, LoRa standby `0x89` e LoRa RX continuous `0x8D`. Não há modo TX `0x8B`, escrita de `RegPaConfig` (`0x09`), API de transmissão ou escrita de FIFO TX. As cinco amostras IRQ/DIO0 foram mantidas como observações elétricas/de registradores; não foram interpretadas como pacote recebido.

- [Log serial completo — NODE_A / WROOM](bench-runs/2026-11-17/monitor-node-a-stage2b1.log)
- [Log serial completo — NODE_B / DevKit](bench-runs/2026-11-17/monitor-node-b-stage2b1.log)

As capturas contêm o fluxo serial desde o ROM boot até o retorno de `app_main`. Sequências ANSI e linhas de resolução de símbolos produzidas no host (que continham caminhos locais do SDK) foram removidas; nenhuma linha de log serial do dispositivo foi omitida.

## Correção e limites

Foi ajustado o tratamento de falha ao iniciar RX: o estado passa a ser considerado potencialmente ativo antes da escrita de `RegOpMode=0x8D`. Se a escrita alcançar o rádio mas a leitura de confirmação falhar, a rotina de limpeza tenta restaurar standby antes de liberar o SPI. Os comentários do driver também foram atualizados para refletir o estágio RX-only atual. A validação real não acionou esse caminho de erro.

Os logs mostram `IRQ=0x00` e `DIO0=0` durante a janela de amostragem. Isso não representa recepção válida e é esperado sem um transmissor. O firmware não lê payload nem RSSI/SNR.

**Conclusão:** ambos os RA-02 passaram na Etapa 2B.1: entraram em RX contínuo com o perfil configurado e verificado e retornaram a LoRa standby, sem transmissão RF pelo firmware. Isso valida a configuração/estado do receptor, **não** um enlace LoRa entre os dois nós.
