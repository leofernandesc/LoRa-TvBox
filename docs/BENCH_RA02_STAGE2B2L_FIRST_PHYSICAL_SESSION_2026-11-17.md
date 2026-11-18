# Etapa 2B.2L — primeira sessão PING/PONG física

**Resultado: PASS — uma sessão controlada bidirecional concluída em bancada.**

## Execução

- Data: 17/11/2026; fuso local America/Manaus (UTC−04:00). A hora civil do enlace não foi preservada: os monitores registram uptime. As imagens reportam compilação às 22:33:58 (NODE_A) e 22:34:40 (NODE_B), horários locais do firmware, não horários de transmissão.
- Branch: `feature/ra02-esp32-bench`.
- Código utilizado: commit `8f8c5dda1d124e34b91adf5ade7c46e3779d7057`.
- Ambiente: ESP-IDF v5.5.6, target `esp32`, flash de 4 MB.
- Ensaio realizado na universidade sob a autorização de uso experimental informada pelo responsável. Este registro não atesta homologação, autorização regulatória específica nem conformidade de EIRP.

| Nó | Placa / rádio | Configuração | Caminho USB | Identificação observada |
|---|---|---|---|---|
| NODE_A | ESP32-WROOM-32D / Ai-Thinker RA-02 (SX1278) | ID 1, peer 2, `sdkconfig.bench-node-a-session.defaults` | `usb-0:4` → `/dev/ttyUSB1` | ESP32-D0WD-V3, revisão 3.1 |
| NODE_B | ESP32 DevKit V1 / Ai-Thinker RA-02 (SX1278) | ID 2, peer 1, `sdkconfig.bench-node-b-session.defaults` | `usb-0:1` → `/dev/ttyUSB0` | ESP32-D0WD-V3, revisão 3.1 |

Ambos os rádios iniciaram com `RegVersion=0x12`, standby `0x89` e RX contínuo. A frequência foi 433,920 MHz, BW 125 kHz, SF7, CR 4/5 e CRC habilitado. A imagem informa PA_BOOST nominal de +2 dBm conduzidos; esse valor não é EIRP medida.

## Build e gravação

Os dois perfis foram compilados em diretórios independentes com ESP-IDF v5.5.6. A gravação foi verificada pelo esptool para bootloader, aplicação e tabela de partições; não foi executado `erase_flash` nem houve alteração de eFuses.

| Imagem | Resultado | SHA-256 da aplicação |
|---|---|---|
| NODE_A | Build e gravação verificados | `de848ae50ff2cefd85b8568b7fbeace1c89a1d30d27a18eec032b3a165000b34` |
| NODE_B | Build e gravação verificados | `b2a5ae5f907fcfc551fd8d982dfa53f527d88e48718b0f48194e9e12cdfa1bd7` |

As imagens reportaram versão de aplicação `8f8c5dd`. O arquivo [image-sha256.txt](bench-runs/2026-11-17/2b2l-physical/image-sha256.txt) identifica os artefatos; builds, identificação dos chips e logs de gravação estão no mesmo diretório.

Na consolidação desta execução, `./tools/test_host.sh` passou em **15/15 grupos**. Os logs de build NODE_A/NODE_B mostram `Project build complete`; os logs de gravação mostram verificação de hash concluída para bootloader, aplicação e tabela de partições.

## Sessão observada

NODE_B recebeu `ARM`; em seguida, NODE_A recebeu `START`. NODE_A gerou o nonce `d9597fe0` e enviou uma única solicitação. NODE_B validou o PING, consumiu a autorização para uma única tentativa e respondeu com PONG ecoando sequência e nonce.

| Sentido / frame | Transmissor | Receptor | Validação do receptor | RSSI / SNR reportados |
|---|---|---|---|---|
| A → B, PING | NODE_A: `TxDone`, seq. 1, 19 bytes | NODE_B: `RxDone` | CRC válido; peer 1; seq. 1; nonce `d9597fe0`; PING válido | −46,00 dBm / +9,25 dB |
| B → A, PONG | NODE_B: `TxDone`, seq. 1, 19 bytes | NODE_A: `RxDone` | CRC válido; peer 2; seq. 1; nonce `d9597fe0`; PONG válido | −44,00 dBm / +9,75 dB |

RSSI/SNR são valores reportados pelo SX1278 e convertidos do formato em quartos de dB usado pelo driver; não são medições calibradas. Nos dois nós o resumo final registrou `tx_attempts=1`, `accepted_rx=1`, zero duplicatas e zero rejeições. Ambos retornaram a LoRa standby; não houve retransmissão, timeout nem novo envio automático.

Os logs seriais da execução, após remoção de artefatos de redraw do terminal e dados identificadores USB, são [NODE_A](bench-runs/2026-11-17/2b2l-physical/node-a-serial.log) e [NODE_B](bench-runs/2026-11-17/2b2l-physical/node-b-serial.log). O restante da evidência de build, gravação, chip e hashes está em [bench-runs/2026-11-17/2b2l-physical/](bench-runs/2026-11-17/2b2l-physical/).

## Conclusão e limites

**PASS:** ocorreu uma sessão PING/PONG física, com 19 bytes por frame, CRC válido, peer, sequência e nonce correlacionados nos dois sentidos, além de `TxDone` e `RxDone` reais em ambos os nós. A implementação 2B.2L foi exercitada de ponta a ponta nos RA-02 da bancada.

O ensaio foi curto e de bancada. Ele não caracteriza alcance, sensibilidade, taxa de erro, estabilidade em campo ou EIRP; não constitui homologação do conjunto nem valida comportamento DTN. Nenhuma afirmação de conformidade regulatória é inferida dos eventos de rádio observados.
