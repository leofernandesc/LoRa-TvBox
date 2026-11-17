# Relatório de validação — Etapa 2A — 17/11/2026

## Escopo e resultado

Validação do firmware de diagnóstico SX1278/RA-02 nos dois ESP32, sem configuração de frequência ou potência e sem habilitar RX, TX, CAD ou troca de pacotes. Os dois nós passaram pelo probe SPI e entraram em LoRa standby. A aplicação terminou após ler o estado e deixou o rádio em standby.

## Repositório e ambiente

- Repositório: `leofernandesc/LoRa-TvBox`.
- Branch: `feature/ra02-esp32-bench`.
- Commit de origem desta validação: `85dffb185d6e409d852a729409033be5bf2ae450`.
- `main` não foi alterada nem mesclada.
- ESP-IDF: `v5.5.6`, instalado em `$HOME/.espressif/v5.5.6/esp-idf`.
- Ferramentas isoladas em `$HOME/.espressif/lora-v5.5.6`; compilador `xtensa-esp32-elf-gcc` 14.2.0; Python 3.12.3; esptool.py 4.13.0.

## Teste host e builds

`./tools/test_host.sh` passou com a saída:

```text
PASS: SPI framing, SX127x RegVersion and fail-closed LoRa standby policy
```

Os builds usaram diretórios e `sdkconfig` independentes:

| Perfil | Hardware | Build / sdkconfig | Target / papel / ID | Flash | Resultado |
|---|---|---|---|---|---|
| NODE_A | ESP32-WROOM-32D | `build/stage2a-node-a-4mb/` | `esp32` / NODE_A / 1 | 4 MB | PASS |
| NODE_B | ESP32 DevKit V1 | `build/stage2a-node-b-4mb/` | `esp32` / NODE_B / 2 | 4 MB | PASS |

Cada binário de aplicação teve 198.368 bytes (`0x306e0`); a menor partição de app era 1 MiB, com 81% livre. Os logs de build estão nos diretórios ignorados `build/stage2a-node-{a,b}-4mb/`.

O CMake informou que o diretório `components/esp_blockdev` da instalação do SDK não contém `CMakeLists.txt` e não adicionou esse componente. A mensagem foi não fatal; ambos os builds completaram sem erro.

## Identificação USB e gravações

Os dois conversores são CP210x e apresentam identificador USB repetido; por isso, foram usados os caminhos físicos `by-path` já associados nos testes anteriores. O mapeamento permaneceu igual: o segundo adaptador (`ttyUSB1`, caminho `usb-0:4`) corresponde ao WROOM/NODE_A; o primeiro (`ttyUSB0`, caminho `usb-0:1`) corresponde ao DevKit/NODE_B. A identidade de placa segue o mapeamento físico confirmado anteriormente, pois o descritor USB sozinho não diferencia os modelos.

| Perfil gravado | Caminho usado | Resultado |
|---|---|---|
| NODE_A / ID 1 | `by-path` do WROOM (`usb-0:4`, `ttyUSB1`) | PASS; ESP32-D0WD-V3 rev. 3.1; hashes verificados |
| NODE_B / ID 2 | `by-path` do DevKit (`usb-0:1`, `ttyUSB0`) | PASS; ESP32-D0WD-V3 rev. 3.1; hashes verificados |

O esptool gravou somente bootloader, aplicação e tabela de partições nos intervalos necessários. Não foi executado apagamento integral da flash nem alteração de eFuses.

## Resultado dos monitores

| Nó | `RegVersion (0x42)` | `RegOpMode (0x01)` | `IRQ` | `DIO_MAPPING1` | `DIO0` | TX |
|---|---:|---:|---:|---:|---:|---|
| NODE_A / WROOM | `0x12` | `0x89` | `0x00` | `0x00` | `0` | Desabilitado |
| NODE_B / DevKit | `0x12` | `0x89` | `0x00` | `0x00` | `0` | Desabilitado |

Os dois logs mostram `LoRa standby OK: RegOpMode(0x01)=0x89` e `TX DISABLED`. `IRQ`, `DIO_MAPPING1` e o nível DIO0 são somente leituras de estado; não foram interpretados como recepção de pacote. Ambos os monitores terminaram normalmente.

- [Log completo do boot e diagnóstico — NODE_A / WROOM](bench-runs/2026-11-17/monitor-node-a-stage2a.log)
- [Log completo do boot e diagnóstico — NODE_B / DevKit](bench-runs/2026-11-17/monitor-node-b-stage2a.log)

As capturas preservam o fluxo serial do boot e da aplicação com sequências ANSI removidas; linhas de resolução simbólica geradas pelo monitor e que continham caminhos locais do SDK foram omitidas.

## Conclusão e limites

**Sim: ambos os RA-02 entraram corretamente em LoRa Standby (`RegOpMode=0x89`) sem transmissão RF pelo firmware.** O resultado confirma o estado digital do transceptor durante o diagnóstico e a ausência de uma rota de TX implementada/acionada nesta etapa. Não houve medição de espectro; estes testes não comprovam enlace, recepção de pacotes, alcance, desempenho de antena ou conformidade regulatória.

Não foram necessárias correções de código. Nenhuma tentativa de TX/RX ou ajuste de frequência, potência, SF, BW, CR ou PA foi realizada.
