# Etapa 2B.2K — primeiro enlace LoRa físico bidirecional

**Resultado: PASS nos dois sentidos, em ensaio curto de bancada.** Em
17/11/2026 (horário local America/Manaus, UTC−04), os dois nós trocaram um
PING físico cada, ambos com `TxDone` no emissor e `RxDone` decodificado, CRC
válido e peer esperado no receptor. Isso
comprova o enlace nesta configuração e neste ensaio; não é caracterização de
alcance, sensibilidade ou conformidade do produto.

## Configuração e condições

| Nó | Placa e rádio | ID / peer esperado | USB físico | Perfil |
|---|---|---|---|---|
| NODE_A | ESP32 WROOM-32D + Ai-Thinker RA-02/SX1278 | 1 / 2 | `usb-0:4` (`ttyUSB1`) | `sdkconfig.bench-node-a-manual.defaults` |
| NODE_B | ESP32 DevKit V1 + Ai-Thinker RA-02/SX1278 | 2 / 1 | `usb-0:1` (`ttyUSB0`) | `sdkconfig.bench-node-b-manual.defaults` |

Os caminhos foram conferidos em `/dev/serial/by-path/` antes da gravação. Os
dois builds usaram ESP-IDF v5.5.6, target `esp32`, flash configurada para 4 MB,
diretórios e `sdkconfig` independentes. Os módulos estavam alimentados em
3,3 V, com as antenas originais conectadas ao IPEX. O operador informou que os
testes estavam autorizados na universidade; o ensaio foi feito sob essa
condição operacional informada. A potência é a configuração nominal de
`+2 dBm` conduzidos no PA_BOOST, não uma medição de potência ou EIRP.

Parâmetros LoRa: 433,920 MHz, BW 125 kHz, SF7, CR 4/5, CRC habilitado. Cada
comando manual montou um quadro de 15 bytes, com payload `PING`, e permitiu
uma tentativa por nó/boot, sem retransmissão automática.

## Firmware gravado

Os dois perfis manuais foram compilados separadamente e gravados nos caminhos
físicos acima. O `esptool verify_flash` confirmou digest correspondente em
ambos. SHA-256 das imagens de aplicação verificadas:

| Nó | SHA-256 BIN |
|---|---|
| NODE_A | `f14af1954cef09bd04b1597d4bd72331aecd34e7a3b53319f3e43db2c1386375` |
| NODE_B | `d59acabfff77449ff1d2584e473c3406af78a121e637b6e1454c2693ba94353a` |

O log de boot identifica `App version: afff2b6`, ESP-IDF v5.5.6 e chip ESP32
rev. 3.1 em cada placa. Os logs de gravação, verificação de flash, hash e
captura serial estão em [bench-runs/2026-11-17/2b2k](bench-runs/2026-11-17/2b2k/).

## Resultados físicos

| Sentido | Evento no emissor | Quadro recebido | Métricas informadas pelo driver | Resultado |
|---|---|---|---|---|
| A → B, 18:52:47 | NODE_A: `PHYSICAL TxDone`, 15 bytes, sem retry | NODE_B: `VALID peer=1 seq=1 bytes=15 crc=OK payload=PING` | RSSI_q4 `-196` (−49,00 dBm calculado); SNR_q4 `39` (+9,75 dB calculado) | PASS |
| B → A, 18:53:05 | NODE_B: `PHYSICAL TxDone`, 15 bytes, sem retry | NODE_A: `VALID peer=2 seq=1 bytes=15 crc=OK payload=PING` | RSSI_q4 `-192` (−48,00 dBm calculado); SNR_q4 `37` (+9,25 dB calculado) | PASS |

Os valores `_q4` são a representação do driver em quartos de dB; as conversões
entre parênteses são aritméticas (`/4`), não medições calibradas. Depois de
cada recepção, o nó receptor reportou `accepted=1 CRC=0 malformed=0`. Os
quadros físicos foram decodificados pelo codec e tracker existentes; não se
usou pacote simulado.

## Falha observada e correção

As tentativas manuais iniciais de NODE_A (18:38:43) e NODE_B (18:40:09)
validaram o staging da FIFO de 15 bytes, mas falharam ao iniciar o modo TX e
restauraram standby; não houve `TxDone` nem retry. Após instrumentar a
verificação, uma nova tentativa A (18:45:18) registrou o detalhe: depois de
solicitar `RegOpMode=0x8B`, a leitura imediata ainda era `0x89`; o firmware
retornou `ESP_ERR_INVALID_RESPONSE` sem iniciar RF. Evidências: [falha inicial
A](bench-runs/2026-11-17/2b2k/node-a-serial.log), [falha inicial
B](bench-runs/2026-11-17/2b2k/node-b-serial.log) e [readback de A após
instrumentação](bench-runs/2026-11-17/2b2k/node-a-serial-after-fix.log). O
driver passou a comparar os modos ignorando os bits reservados conforme a
regra já usada nas transições seguras, mas o readback imediato ainda ocorria
antes de o modo solicitado se estabilizar.

Foi aplicada uma espera única de 10 ms antes de validar o readback de
`RegOpMode` na função manual de início de TX, alinhada ao intervalo de
estabilização já usado pelas transições seguras do driver. O log registra
explicitamente a falha em caso de divergência. Não foram alterados frequência,
potência ou conteúdo, e não foi adicionado retry. Após a correção, ambos os
sentidos passaram. Os dois testes novos da máscara de bits reservados também
foram adicionados ao teste host de enquadramento/modos.

## Validação de software e build

- `./tools/test_host.sh`: **14/14 grupos PASS**.
- `SANITIZE=1 ./tools/test_host.sh`: **14/14 grupos PASS** com ASan/UBSan.
- Builds manuais NODE_A e NODE_B: **PASS**, ESP-IDF v5.5.6, ESP32, flash 4 MB.
- Auditoria ELF dos perfis manuais: **PASS**; apenas a configuração manual
  explícita contém o caminho de PING físico.
- Gravação e `verify_flash`: **PASS** nos dois dispositivos.
- `git diff --check`: **PASS**.

As imagens normais de bancada continuam sem autorização de TX. O firmware
manual permite uma tentativa explícita por boot, com retorno a RX e sem retry
automático.

## Evidências

- [Serial completo NODE_A, imagem final](bench-runs/2026-11-17/2b2k/node-a-serial-after-settle.log)
- [Serial completo NODE_B, imagem final](bench-runs/2026-11-17/2b2k/node-b-serial-after-settle.log)
- [Logs de flash e verificação](bench-runs/2026-11-17/2b2k/)
- [Manifesto SHA-256 das imagens finais](bench-runs/2026-11-17/2b2k/image-sha256-final.txt)
- [Saída de `idf.py --version`](bench-runs/2026-11-17/2b2k/idf-version.log), [testes host](bench-runs/2026-11-17/2b2k/host-tests.log), [ASan/UBSan](bench-runs/2026-11-17/2b2k/host-sanitizers.log), [builds](bench-runs/2026-11-17/2b2k/) e [auditorias ELF](bench-runs/2026-11-17/2b2k/).

As capturas seriais preservam os boot logs e toda a janela de 180 s. O monitor
NODE_A também registrou uma rajada de texto espúrio ao reconectar e uma linha
periódica parcialmente ilegível; o boot subsequente, os dois eventos do enlace
e os contadores finais estão legíveis. Nenhum contador de erro RX aumentou.
MACs exibidos pelo esptool e prefixos locais de diretório foram redigidos nas
cópias versionadas; as linhas funcionais do firmware foram mantidas. Os
terminadores de linha foram normalizados para LF e espaços de fim de linha
removidos nas cópias de texto.
Na captura inicial do NODE_A, NULs foram representados por `\0` e bytes
inválidos por U+FFFD para manter o arquivo textual legível; as linhas de boot
e diagnóstico citadas acima foram preservadas.

## Limitações e próxima etapa

Foram enviados apenas dois quadros, um em cada sentido, sem ensaio de perda,
alcance ou variação de ambiente. Potência conduzida, EIRP, resposta de antena,
emissões e incerteza instrumental não foram medidos. O resultado valida este
enlace físico curto, não homologação nem operação irrestrita.

Próximo passo recomendado: consolidar os resultados e evoluir o acionamento
manual para um fluxo de comunicação bidirecional explicitamente limitado, com
eventos e timeouts testáveis. Manter limites de quadros por sessão, sem retries
automáticos ou descoberta/DTN nesta próxima incrementação.
