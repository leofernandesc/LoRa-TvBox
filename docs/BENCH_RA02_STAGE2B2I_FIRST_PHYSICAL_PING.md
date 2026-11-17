# Etapa 2B.2I — preparação e primeiro PING físico

Execução em 17/11/2026, horário de Manaus (UTC−04). Branch
`feature/ra02-esp32-bench`. A base sincronizada é
`0a2de64eea4a5b08c7934cc73a4286537151d637`. Os binários desta sessão incluem
as correções locais abaixo sobre esse commit.

## Preparação e gravação

Montagem declarada pelo responsável: RA-02/SX1278 externo em cada placa,
alimentado por 3V3 do ESP32 e antena original ligada diretamente ao IPEX.
Preflight em RX a 433,920 MHz, BW 125 kHz, SF7, CR4/5, cabeçalho explícito e
CRC configurado. O PA do perfil manual é nominalmente +2 dBm quando usado.
Potência conduzida, EIRP e emissões não foram medidas nesta execução.

| Nó | Placa e ID | Porta física confirmada | Defaults | Aplicação SHA-256 |
|---|---|---|---|---|
| NODE_A | WROOM-32D, 1 | `usb-0:4` → `/dev/ttyUSB1` | `sdkconfig.bench-node-a-manual.defaults` | `b24377ef507a08f1fea5331a9d3b25c075805a5183815c1dcd364e6db571264b` |
| NODE_B | DevKit V1, 2 | `usb-0:1` → `/dev/ttyUSB0` | `sdkconfig.bench-node-b-manual.defaults` | `8e8a44e3338ed2dffcaaa9c38bb72013fa1a52e937333a74f71b87192bc5775c` |

ESP-IDF v5.5.6, ESP32, flash 4 MB e SDKCONFIG independente por nó. Builds manuais
em `build/stage2b2i-manual-a` e `build/stage2b2i-manual-b`. O esptool
identificou ESP32-D0WD-V3 rev. 3.1 nos dois caminhos. A gravação ocorreu das
17:57:22 às 17:57:41 a 115200 baud e verificou os hashes da aplicação,
bootloader e tabela de partições em ambas as placas. Apenas os setores usados
pelas imagens foram gravados. Nenhum apagamento integral ou alteração de eFuse.

## Correções e validação local

- Uma linha UART longa podia deixar um sufixo `PING` ser interpretado como
  novo comando. O parser descarta a linha até CR ou LF e aceita novamente a
  próxima linha exata. A regressão host cobre o descarte e a recuperação.
- O log de RxDone agora inclui a comparação do payload com `PING` e o estado
  do CRC. Em cabeçalho explícito, o driver exige o bit `CrcOnPayload` em
  `RegHopChannel`, além da ausência de `PayloadCrcError`. A regressão cobre
  RxDone com CRC ausente. Ver [Semtech SX1276/77/78/79 Rev. 7, pp. 29–30 e 112](https://cdn.sparkfun.com/assets/7/7/3/2/2/SX1276_Datasheet.pdf).
- 14/14 grupos host passaram em execução normal e com ASan/UBSan.
  Os quatro builds ESP-IDF e as auditorias dos ELFs passaram. Os dois perfis
  normais continuam sem símbolos de TX manual. Os manuais não incluem os
  símbolos de simulação. Parâmetros de potência, janela, timeout e quantidade
  foram preservados.

## Resultados físicos

Os dois firmwares manuais iniciaram em RX contínuo após reset conjunto às
17:57:51. O script de captura abriu as duas portas a 115200 baud, fez reset
por RTS e leu as saídas seriais. Foram preservados os trechos de saída com
repetição ou caracteres ilegíveis observados na captura.

- [Serial NODE_A](bench-runs/2026-11-17/2b2i/node-a-observe.log)
- [Serial NODE_B](bench-runs/2026-11-17/2b2i/node-b-observe.log)
- [Repetição RX NODE_A](bench-runs/2026-11-17/2b2i/rx-recheck/node-a-observe.log)
- [Repetição RX NODE_B](bench-runs/2026-11-17/2b2i/rx-recheck/node-b-observe.log)
- [Reset isolado do NODE_B](bench-runs/2026-11-17/2b2i/node-b-isolated-boot.log)

| Sentido | PING de TX | TxDone | RxDone válido | CRC / peer / sequência / payload | RSSI / SNR |
|---|---|---|---|---|---|
| A→B | Não executado | Não observado | Não observado | Sem amostra | Sem amostra |
| B→A | Não executado | Não observado | Não observado | Sem amostra | Sem amostra |

Na primeira janela, NODE_A completou 180 s e encerrou normalmente. NODE_B
encerrou aos 151 s com `Unexpected TxDone IRQ in RX-only firmware: 0x9e` e
`ESP_ERR_INVALID_STATE`. Esse valor foi lido durante polling de RX, com
`attempted_tx=0` no último contador e nenhum comando UART enviado. Não houve
TxDone correlacionado a um envio. O resumo em ambos registrou zero em
`accepted`, `CRC`, `malformed` e `unexpected_peer`.

No reset conjunto às 18:01:08, A voltou a RX, enquanto B reportou
`RegVersion=0x00` e `ESP_ERR_INVALID_RESPONSE` antes de configurar RX. A
captura foi encerrada às 18:01:20 por falta de prontidão em B. O reset
isolado de B às 18:01:53 reproduziu `0x00`. Os dois sintomas indicam uma
leitura não confiável no caminho SPI do NODE_B. A causa elétrica, o módulo
e a integridade das conexões continuam sem diagnóstico conclusivo. Nenhum
ajuste de potência ou supressão da checagem foi feito.

**Conclusão: PARTIAL.** Builds e gravações concluídos. O enlace está bloqueado
pela falha de diagnóstico do NODE_B e pela confirmação pendente de que a
emissão é permitida nas condições da bancada. Nenhum comando PING foi enviado.
Para isolar a falha, medir VCC entre 3V3 e GND no RA-02 do NODE_B durante o
boot e, se estiver normal, verificar continuidade do caminho SPI com a
montagem desenergizada. Depois de recuperar `RegVersion=0x12` e RX estável,
repetir o teste A→B seguido de B→A, sob as condições permitidas. Ver
[Ato Anatel 14.448, item 4.1.5](https://informacoes.anatel.gov.br/legislacao/atos-de-requisitos-tecnicos-de-gestao-do-espectro/2017/1139-ato-14448)
e [Resolução 680, Anexo, art. 4º](https://informacoes.anatel.gov.br/legislacao/resolucoes/2017/936-resolucao-680).
