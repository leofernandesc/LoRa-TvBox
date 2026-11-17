# LoRa-TvBox — plano de bancada RA-02 / SX1278

**Branch:** `feature/ra02-esp32-bench`  
**Objetivo:** desenvolver e verificar o transporte LoRa em hardware disponível sem alterar a arquitetura final Heltec V4/SX1262.  
**Estado:** etapa 1 implementada como diagnóstico SPI; ainda sem build ESP-IDF ou ensaio de placa neste ambiente.

## Hardware e conexões propostas

| Função | Nó A | Nó B |
|---|---|---|
| Controlador | ESP32-WROOM-32D | ESP32 DevKit V1 |
| Rádio | Ai-Thinker RA-02 / SX1278 | Ai-Thinker RA-02 / SX1278 |
| Alimentação | RA-02 VCC → 3V3 estável | RA-02 VCC → 3V3 estável |
| Terra | RA-02 GND → GND comum | RA-02 GND → GND comum |
| SCK | GPIO18 | GPIO18 |
| MISO | GPIO19 | GPIO19 |
| MOSI | GPIO23 | GPIO23 |
| NSS / CS | GPIO27 | GPIO27 |
| RESET | GPIO14 | GPIO14 |
| DIO0 (futuro RX) | GPIO26 | GPIO26 |

**Atenção:** são ligações de bancada propostas, não pinagem nativa fixa do módulo ESP32. Verificar rótulos dos pinos físicos em **cada uma** das duas placas. Não conectar 5 V aos pinos VCC ou de sinal do RA-02; utilizar fios curtos, terra comum e fonte 3,3 V estável com margem para picos de corrente. Não presumir que a alimentação 3V3 da placa atenderá às correntes de TX até verificá-la. Não usar a antena Ziisor 860–960 MHz no RA-02, pois este opera em 410–525 MHz. A identificação das quatro antenas disponíveis está pendente.

## Sequência das entregas

| Etapa | Implementação | Critério de aceite |
|---|---|---|
| 1 — Fundação | Projeto ESP-IDF `esp32`, GPIOs configuráveis, SPI modo 0 / 1 MHz, reset e leitura `RegVersion` | Teste host OK; em placa, resposta 0x12 para ambos os módulos |
| 2 — Comunicação física | Perfil RF legal e compatível, inicialização LoRa, TX/RX com CRC e métricas | A ↔ B com payload conhecido, RSSI/SNR, testes de perda |
| 3 — Descoberta | Beacons, papel e identificação, sessão única, backoff | Encontrar vizinho e alternar turnos |
| 4 — DTN | Modelo de registros, ordenação recente→antigo, buffer e mock de datalogger | Duplicatas, snapshots e interrupções testados |
| 5 — Gateway | Confirmação somente após persistência e autenticação; integração TV Box a seguir | Nenhuma exclusão indevida, retomada após falhas |

**Limites da etapa 1:** apenas leitura de registrador via SPI; não configura banda, antena, potência ou TX. `RegVersion=0x12` confirma uma resposta coerente com a família SX127x, mas não prova alcance, integridade do RF ou funcionamento da antena.

## Compilação e verificação da etapa 1

Com ESP-IDF **v5.5.6** instalado/ativado:

```bash
idf.py --version            # confirmar v5.5.6
idf.py set-target esp32
idf.py menuconfig            # LoRa-TvBox: RA-02 bench
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor   # somente após autorização e revisão da ligação
```

Ajustar a porta serial real de cada placa. Em `menuconfig`, escolher `NODE_A` / `NODE_B`, `node_id` **distintos** (por exemplo 1 e 2) e GPIOs conforme a ligação. Para compilar duas configurações isoladas, gerar `sdkconfig`/diretórios de build separados, ou fazer cada build em cópias de trabalho diferentes. Não usar dois `sdkconfig` distintos sobre o mesmo diretório de build.

Teste host independente do SDK:

```bash
./tools/test_host.sh
```

Logs esperados: `TX DISABLED` seguido por `RegVersion(0x42)=0x12` em caso de SPI funcional. `0x00`, `0xFF` ou outro valor resulta em falha explícita. Não executar transmissão RF antes de verificar antenas, conectores, faixa permitida e potência de acordo com regulamentação brasileira e ambiente de ensaio.

## Referências técnicas

- [Ai-Thinker RA-02 / SX1278 — documentação do fabricante](https://docs.ai-thinker.com/en/Ra-02/index.html)
- [Semtech SX1276/77/78/79 — datasheet (RegVersion em 0x42, reset 0x12)](https://media.digikey.com/pdf/Data%20Sheets/Semtech%20PDFs/SX1276-79_DS_Rev3.PDF)
- [ESP-IDF 5.5.6 / ESP32 — SPI Master](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/peripherals/spi_master.html)
