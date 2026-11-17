# Etapa 2B.1 — perfil de recepção SX1278/RA-02 (sem TX)

**Branch:** `feature/ra02-esp32-bench`  
**Base validada:** Etapa 2A, `RegVersion=0x12` e `RegOpMode=0x89` nos dois dispositivos.  
**Objetivo desta entrega:** configurar o receptor LoRa, verificar os registradores e retornar a standby, antes do primeiro teste irradiado.

## Configuração provisória de bancada

| Parâmetro | Valor |
|---|---|
| Centro | 433.920.000 Hz |
| RegFrf (0x06..0x08) | `0x6C 0x7A 0xE1`, equivalente a 433.919.983 Hz aproximadamente |
| Largura de banda | 125 kHz |
| Spreading factor | 7 |
| Coding rate | 4/5 |
| Cabeçalho | Explícito |
| CRC LoRa | Habilitado no modem |
| Preâmbulo | 8 símbolos |
| Sync word | 0x12 (público, não autenticação) |
| Payload RX máximo configurado | 64 bytes |
| DIO0 | RxDone (amostragem somente; sem ISR) |

O perfil é fixo nesta etapa e o gerador de FRF utiliza inteiros de 64 bits. O validador de perfil rejeita frequências cujo canal nominal BW125 extrapole 433–435 MHz. Ele **não** comprova conformidade de espectro, emissões espúrias, homologação ou EIRP.

## Comportamento esperado

1. Iniciar e detectar SX1278 com `RegVersion=0x12`.
2. Executar transição segura de FSK standby → sleep → LoRa sleep → LoRa standby (validada na Etapa 2A).
3. Programar somente registradores de RX permitidos, com leitura de confirmação após cada escrita. Não escrever `RegPaConfig`, `RegFifo` nem FIFO TX.
4. Limpar flags antigas de IRQ por comando `write-one-to-clear`, limitado ao registrador IRQ.
5. Entrar em LoRa RX continuous (`RegOpMode=0x8D`) e coletar cinco amostras de IRQ/DIO0, espaçadas em 200 ms.
6. Voltar a LoRa standby (`RegOpMode=0x89`) e liberar o SPI.
7. **Nunca entrar em TX (`0x8B`)**. Não há interpretação de pacote recebido, RSSI, SNR ou dados nesta etapa.

Falhas de escrita, leitura, SPI e transição devem resultar em logs de erro e interrupção do fluxo; a rotina de liberação tenta sair de RX antes de liberar SPI. A ausência de pacotes é normal, pois nenhum nó transmitirá.

## Procedimento de validação

1. Atualizar a branch com segurança, preservando o `.config/` local e o stash.
2. Ativar ESP-IDF v5.5.6 (target `esp32`) já instalado.
3. Executar `./tools/test_host.sh` e builds independentes NODE_A e NODE_B, com os perfis `sdkconfig.bench-node-*.defaults`.
4. Se compilar, verificar portas `/dev/serial/by-path/` e gravar as duas placas autorizadas.
5. Conferir nos dois logs:
   - `RA-02 SPI probe OK: RegVersion(0x42)=0x12`
   - `LoRa standby OK: RegOpMode(0x01)=0x89`
   - `RX profile OK: center=433920000 Hz, BW=125k SF7 CR4/5 CRC=ON`
   - `RX continuous OK: RegOpMode(0x01)=0x8D; TX DISABLED`
   - cinco amostras RX e `RX stopped: LoRa standby restored`
6. Documentar resultados de build/hardware e eventuais correções em um commit consolidado na branch de bancada.
7. Não ativar TX nem fazer ensaio de enlace nesta execução.

## Resultado da execução — 17/11/2026

**Etapa 2B.1 aprovada nos dois nós.** Ambos foram compilados com ESP-IDF v5.5.6 / target `esp32`, gravados nas portas físicas previamente mapeadas e reiniciados pelo monitor serial. Em cada rádio, o firmware leu `RegVersion=0x12`, verificou `RegOpMode=0x89`, configurou e conferiu os registradores do perfil RX, entrou em RX contínuo (`0x8D`), fez cinco amostras e retornou a standby (`0x89`). TX e PA permaneceram sem caminho de controle.

| Nó | Papel / placa | RegVersion | Standby inicial | RX contínuo | Amostras IRQ/DIO0 | Standby final |
|---|---|---:|---:|---:|---|---:|
| NODE_A | ID 1 / ESP32-WROOM-32D | `0x12` | `0x89` | `0x8D` | cinco: `0x00 / 0` | `0x89` |
| NODE_B | ID 2 / ESP32 DevKit V1 | `0x12` | `0x89` | `0x8D` | cinco: `0x00 / 0` | `0x89` |

O driver faz leitura de retorno após cada escrita de configuração RX; `RX profile OK` só é registrado quando todas coincidem. A mudança de modo RX e o retorno a standby também são verificados por leitura de `RegOpMode`. As amostras de IRQ/DIO0 são apenas níveis observados, não indicam recepção válida; nenhum pacote foi transmitido ou interpretado.

- [Relatório consolidado da execução](BENCH_RA02_STAGE2B1_RUN_2026-11-17.md)
- [Log serial completo — NODE_A / WROOM](bench-runs/2026-11-17/monitor-node-a-stage2b1.log)
- [Log serial completo — NODE_B / DevKit](bench-runs/2026-11-17/monitor-node-b-stage2b1.log)

## Condição para etapa 2B.2

A aquisição de RX sozinha não comprova enlace LoRa. Antes de transmitir em 433 MHz, verificar faixa de operação e limites de potência e emissões do conjunto (PA + antena + cabo), homologação aplicável e ambiente de teste.

O [Ato 14.448/2017 da Anatel, item 4.1.5](https://informacoes.anatel.gov.br/legislacao/atos-de-requisitos-tecnicos-de-gestao-do-espectro/2017/1139-ato-14448) prevê até 10 mW EIRP na faixa 433–435 MHz para equipamento de radiação restrita, com limites adicionais fora da faixa. O valor é para potência **irradiada equivalente** e não um `setTxPower(10)`.

## Fontes técnicas

- [Semtech SX1276/77/78/79 — datasheet e mapa de registradores](https://robu-prod-media.s3.ap-south-1.amazonaws.com/uploads/2021/05/SKU-975781-datasheet.pdf)
- [ESP-IDF v5.5.6, ESP32 — SPI Master](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/peripherals/spi_master.html)
