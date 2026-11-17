# Etapa 2B.2A — recepção de quadros e codec de enlace experimental

**Branch:** `feature/ra02-esp32-bench`  
**Hardware:** RA-02/SX1278 com ESP32-WROOM-32D (NODE_A/1) e ESP32 DevKit V1 (NODE_B/2).  
**Base validada:** Etapa 2B.1, perfil RX 433,920 MHz / BW125 / SF7 / CR4/5 / CRC.  
**Status em 17/11/2026:** testes host, builds, gravações e janela RX executados nos dois nós; TX permanece ausente. Não houve `RxDone`, portanto a leitura de FIFO ainda não foi exercitada fisicamente.

## Formato binário de ensaio, não DTN

O componente `link_packet` não depende do ESP-IDF e oferece encoder/decoder de quadros para o **futuro** transmissor autorizado. Um quadro PING mede de **11 a 43 bytes**, com layout:

| Offset | Tamanho | Conteúdo |
|---|---:|---|
| 0–1 | 2 | Magic ASCII `LT` |
| 2 | 1 | Versão `0x01` |
| 3 | 1 | Tipo PING `0x01` |
| 4–5 | 2 | `sender_id` uint16 big-endian, não zero |
| 6–9 | 4 | `sequence` uint32 big-endian, não zero |
| 10 | 1 | Comprimento `payload`, de 0 a 32 |
| 11–42 | 0–32 | Payload binário |

Validação exata do tamanho, da versão, do tipo, do ID e do contador. A única integridade de transporte é o CRC ativado no rádio, **não** autenticação. A mensagem não é um registro DTN nem um ACK. O parser não aceita bytes extras, quadro truncado nem versão não reconhecida. O rastreador espera apenas o peer oposto da bancada, sinaliza duplicata ou sequência antiga e contabiliza lacunas. Não implementa rollover de sequência, múltiplos peers ou persistência — tudo isso exige arquitetura posterior.

## Caminho RX no SX1278

1. Inicializar, ler `RegVersion=0x12`, entrar em LoRa standby e configurar o perfil RX já testado.
2. Entrar em `RegOpMode=0x8D` e consultar `RegIrqFlags(0x12)` aproximadamente a cada 20 ms, durante 10 segundos.
3. Tratar `RxDone`, `PayloadCrcError` e `RxTimeout`; `TxDone` inesperado gera erro de estado.
4. Para quadro `RxDone` sem CRC inválido, ler `RegRxNbBytes(0x13)`; tamanho permitido no FIFO: 1 a **64 bytes**.
5. Ler `RegFifoRxCurrentAddr(0x10)`, posicionar `RegFifoAddrPtr(0x0D)`, ler FIFO por transações de no máximo **16 bytes úteis**.
6. Ler `RegPktSnrValue(0x19)` e `RegPktRssiValue(0x1A)`. Estimar SNR/RSSI em unidades **q4 = 0,25 dB**, com offset LF nominal -164 dBm, sem pretensão de calibração.
7. Limpar somente as flags RX relevantes (registrador W1C); validar quadro experimental e registrar contadores, sem logar o payload externo.
8. Ao fim ou na falha, tentar retornar a standby e liberar SPI. Aumentado `max_transfer_sz` do barramento para 24 bytes, sem DMA, permitindo bursts de até 17 bytes de SPI.

O codec está preparado para uma futura geração de quadros de ensaio, mas **não há chamada de TX, configuração de PA, escrita na FIFO TX ou comando de modo TX neste firmware**. Com os dois nós em RX, é normal observar zero pacotes válidos.

## Validações executadas e pendentes

- Os quatro grupos de testes host passaram: framing/modos seguros, perfil RX/whitelist, codec/limites/sequência e classificação IRQ/CRC/RSSI/SNR.
- Builds ESP-IDF v5.5.6 para NODE_A/1 e NODE_B/2: **PASS**, com `esp32`, flash 4 MB e `sdkconfig` independentes.
- Flashes nos dois ESP32: **PASS**, hashes verificados; sem erase integral ou alteração de eFuses.
- Ambos reportaram `RegVersion=0x12`, `RegOpMode=0x89` → perfil RX → `RegOpMode=0x8D`, dez segundos de escuta, retorno a standby e `radio_error=0`.
- Resultado esperado sem transmissor: `accepted=0`, `CRC_fail=0` e demais contadores zero.
- **Pendente:** uma recepção real de quadro com `RxDone` que exercite `RegRxNbBytes`, ponteiro e FIFO SPI, seguida de validação de codec e métricas com dados provenientes do rádio. Não houve essa evidência nesta etapa.

O [relatório da execução](BENCH_RA02_STAGE2B2A_RUN_2026-11-17.md) e os [logs seriais](bench-runs/2026-11-17/) registram os resultados. A [revisão RF](BENCH_RA02_STAGE2B2_RF_GATE.md) continua sendo condição separada antes de qualquer transmissor; TX não foi habilitado nem testado.

Referências: [Semtech, SX1276/77/78/79, registradores FIFO/RSSI/IRQ](https://s3.amazonaws.com/snapeda/datasheet/SX1276_Semtech.pdf); [Espressif, SPI Master IDF v5.5.6](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/peripherals/spi_master.html).
