# Etapa 2B.2C — staging de FIFO TX por SPI, com rádio em standby

**Branch:** `feature/ra02-esp32-bench`  
**Base já validada:** 2B.2B, 5/5 testes host e dois builds/gravações ESP-IDF 5.5.6, TX desligado; nenhum pacote recebido.  
**Estado desta entrega:** validada nas duas placas em 17/11/2026; seis grupos host PASS, builds e gravações concluídos, FIFO de 15 bytes comparada com sucesso em standby. Veja o [relatório de execução](BENCH_RA02_STAGE2B2C_RUN_2026-11-17.md).

## Objetivo específico

Verificar que o ESP32 consegue gravar um PING **de 15 bytes** na área reservada da FIFO TX do SX1278/RA-02 e recuperar exatamente os mesmos bytes, sem entrar em modo TX e sem configurar potência.

O SX1278 mantém um FIFO circular compartilhado de 256 bytes. O perfil RX mantém `RegFifoRxBaseAddr=0x00`, enquanto o staging TX utiliza `RegFifoTxBaseAddr=0x80`. Os registradores `RegFifoAddrPtr=0x0D`, `RegFifoTxBaseAddr=0x0E`, `RegPayloadLength=0x22` e `RegFifo=0x00` são usados exclusivamente para preparar/verificar bytes na FIFO. **Escrever dados no FIFO não é comando de transmitir**; somente a futura entrada em modo LoRa TX (que esta versão não suporta) iniciaria emissão.

## Fluxo implementado

1. `app_main` prepara um PING na RAM e o plano dry-run (3 quadros × 15 bytes, 2 s planejados, ToA nominal 46.336 µs/quadro).
2. Executa o diagnóstico de 10 segundos em RX contínuo, como na etapa validada.
3. Sai de RX e confirma `RegOpMode=0x89` (standby).
4. `ra02_radio_stage_tx_fifo` verifica precondições e recusa chamadas repetidas, fora de standby ou com tamanho fora de **11 a 43 bytes**.
5. Escreve `0x80` em `RegFifoTxBaseAddr` e `RegFifoAddrPtr`, com readback de registrador.
6. Escreve bytes em bursts SPI de no máximo **16 bytes úteis**, separados por comando `RegFifo` (CS/SPI). A configuração do barramento já suporta até 24 bytes por transação.
7. Reinicia o ponteiro FIFO em `0x80`, lê de volta os mesmos bytes pela SPI e compara byte por byte. Qualquer diferença gera erro, sem marcar o staging como aprovado.
8. Somente depois de todos os bytes conferidos escreve `RegPayloadLength=0x0F` (15 decimal) com readback. Confirma novamente standby.
9. Registra `TX FIFO STAGED (NO RF)` ou falha e libera o barramento. **Nunca grava RegPaConfig ou RegOpMode=0x8B**.

O código de montagem do burst e a whitelist estreita de registradores são independentes do ESP-IDF, permitindo testes host. A lista permite escrita apenas a `0x0E=0x80`, `0x0D=0x80` e `0x22=comprimento de 11 a 43`, além das operações explícitas de `RegFifo` para os dados. Não há comando de transmissão, temporizador de TX, retry de transmissão ou PA.

A FIFO persiste o quadro até ser sobrescrita/resetada; essa presença **não** indica transmissão nem recepção de um pacote. Para efeitos de aceitação, o transceptor deve permanecer em standby e os logs devem registrar ausência de RF TX pelo firmware. Não há medição independente de espectro.

## Critérios de validação local

- `./tools/test_host.sh`: seis grupos PASS, inclusive guardas, framing e limites do novo staging.
- Dois builds isolados NODE_A/ID 1 e NODE_B/ID 2 (ESP-IDF v5.5.6, `esp32`, flash 4 MB).
- Auditoria: nenhum `RegPaConfig=0x09`, PA DAC, `RegOpMode=0x8B` ou API para emitir pacotes. Registros de FIFO só usados **após** RX parar e modo standby confirmado.
- Dois flashes após identificação física das portas USB. Verificar `RegVersion=0x12`, standby `0x89`, RX `0x8D`, janela de 10 segundos e retorno a standby.
- Log esperado para **cada** nó: `TX FIFO STAGED (NO RF): bytes=15 readback=PASS standby=0x89`.
- Em falha de readback, investigar MISO/MOSI, ponteiro FIFO, estado de rádio, sequência de CS e integridade elétrica, sem habilitar TX.
- Registrar evidências e commit único na branch de bancada; não tocar `main`, `.config/` nem stashes.

## Próxima etapa e gate RF

Este ensaio valida apenas a preparação da FIFO. Para obter um **PING real por rádio**, ainda precisaremos de potência TX conduzida e EIRP justificadas, antenas/cabos, capacidade de 3,3 V nos picos de TX, condições do laboratório e exigências regulatórias conforme [BENCH_RA02_STAGE2B2_RF_GATE.md](BENCH_RA02_STAGE2B2_RF_GATE.md). O dado de 10 mW EIRP para 433–435 MHz **não** autoriza sozinho o módulo montado a irradiar.

Não habilitar transmissão nem propor um valor arbitrário para `RegPaConfig` nesta entrega.

## Referências

- [Semtech SX1276/77/78/79 — FIFO e registers](https://www.mouser.com/catalog/specsheets/semtech%20corporation_semt-s-a0007665073-1.pdf)
- [ESP-IDF 5.5.6 — SPI Master](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/peripherals/spi_master.html)
- [Anatel — Ato 14.448/2017](https://informacoes.anatel.gov.br/legislacao/atos-de-requisitos-tecnicos-de-gestao-do-espectro/2017/1139-ato-14448)
