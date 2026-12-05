# Guia de Hardware, Pinagem e Perfis RF (Heltec V4/V3/V2 & Bancada 433 MHz)

Implementação de referência: [`Kconfig.projbuild`](../main/Kconfig.projbuild), [`lora_hal.h`](../components/lora_hal/include/lora_hal.h), [`sx126x_driver.c`](../components/lora_hal/sx126x_driver.c) e [`sx127x_driver.c`](../components/lora_hal/sx127x_driver.c).

---

## 1. Mapeamento Padrão de Pinos por Placa

Todos os GPIOs possuem valores padrão automáticos no menu `Kconfig` conforme a placa escolhida, mas **podem ser customizados via `idf.py menuconfig`** caso uma revisão específica de PCB ou montagem em protoboard utilize pinos distintos.

| Sinal / Função | **Heltec LoRa V4** *(Padrão)* | **Heltec LoRa V3** | **Heltec LoRa V2 / SX1276** | **Bancada 433 (ESP32 + RA-02)** |
|---|---:|---:|---:|---:|
| **MCU Target ESP-IDF** | `esp32s3` | `esp32s3` | `esp32` | `esp32` |
| **Transceptor LoRa** | `SX1262` | `SX1262` | `SX1276` | `SX1278` |
| **SPI NSS (CS)** | `GPIO 8` | `GPIO 8` | `GPIO 18` | `GPIO 27` |
| **SPI SCK** | `GPIO 9` | `GPIO 9` | `GPIO 5` | `GPIO 18` |
| **SPI MOSI** | `GPIO 10` | `GPIO 10` | `GPIO 27` | `GPIO 23` |
| **SPI MISO** | `GPIO 11` | `GPIO 11` | `GPIO 19` | `GPIO 19` |
| **Radio NRST** | `GPIO 12` | `GPIO 12` | `GPIO 14` | `GPIO 14` |
| **Radio BUSY** | `GPIO 13` | `GPIO 13` | `-1` *(N/A)* | `-1` *(N/A)* |
| **Radio IRQ (`DIO1` / `DIO0`)** | `GPIO 14` (`DIO1`) | `GPIO 14` (`DIO1`) | `GPIO 26` (`DIO0`) | `GPIO 26` (`DIO0`) |
| **Vext Power Control** | `GPIO 36` *(ativo baixo)* | `GPIO 36` *(ativo baixo)* | `GPIO 21` *(ativo baixo)* | `-1` *(N/A)* |
| **Heltec V4 FEM `CSD`** | `GPIO 2` | `-1` | `-1` | `-1` |
| **Heltec V4 FEM `CPS`** | `GPIO 46` | `-1` | `-1` | `-1` |
| **TCXO via `DIO3`** | `Sim (1,8 V)` | `Sim (1,8 V)` | `Não` | `Não` |
| **RF Switch via `DIO2`** | `Sim` | `Sim` | `Não` | `Não` |
| **UART TV Box (`TX / RX`)** | `GPIO 43 / GPIO 44` | `GPIO 43 / GPIO 44` | `GPIO 17 / GPIO 16` | `GPIO 17 / GPIO 16` |

> [!IMPORTANT]
> **Cuidado com Antena e Revisão da Heltec V4:**
> 1. **Nunca energize ou transmita sem antena compatível conectada ao conector U.FL/IPEX**, especialmente na Heltec V4 que possui estágio amplificador de front-end (FEM).
> 2. Verifique na serigrafia/esquemático da sua revisão exata da Heltec V4 (`V4.2` / `V4.3`, variante `915 MHz`) se os pinos de controle do FEM (`CSD`/`CPS`) coincidem com os defaults (`GPIO 2` e `GPIO 46`); se não houver FEM externo na variante adquirida, defina `CONFIG_LTV_PIN_FEM_CSD=-1` e `CONFIG_LTV_PIN_FEM_CPS=-1`.

---

## 2. Planos de Frequência e Conformidade Espectral

### 2.1 Produção: Faixa `915–928 MHz` (`LTV_BAND_915_928`)
No Brasil (ANATEL — Ato 14.448 / Plano AU915), a subfaixa `907,5–915,0 MHz` não deve ser utilizada por coincidir com enlaces celulares SMP. Por isso, todo o plano de canais opera estritamente acima de `915,0 MHz`:
- **Canal de Controle (`Discovery` / `Handshake`):** `915,500 MHz` (`BW 500 kHz / SF8`).
- **8 Canais Ortogonais de Rajada (`Data Burst`):** `916,7 MHz`, `917,9 MHz`, `919,1 MHz`, `920,3 MHz`, `921,5 MHz`, `922,7 MHz`, `923,9 MHz` e `925,1 MHz` (espaçamento de `1,2 MHz`, `BW 500 kHz / SF7 / CR 4/5`).
- **Vantagem regulatória de `BW 500 kHz`:** com largura de banda de 6 dB $\ge 500\,\text{kHz}$, o sinal opera sob as regras de modulação digital de banda larga (DTS), respeitando os limites legais de potência e densidade espectral sem exigir salto em 50 canais estreitos.

### 2.2 Bancada de Testes: Faixa `433 MHz` (`LTV_BAND_433_ISM`)
Projetada para validação de software e bancada usando módulos `Ai-Thinker RA-02 (SX1278)` ou `SX1268`:
- **Canal de Controle:** `433,350 MHz`.
- **Canal de Rajada:** `433,920 MHz` (suporta tanto `BW 500 kHz / SF7` em ensaio controlado de bancada quanto `BW 250 kHz` ou `BW 125 kHz` ajustando `CONFIG_LTV_BURST_BW_KHZ` no `sdkconfig.bench_433_ra02`).

---

## 3. Ajustes Críticos de Hardware Implementados nos Drivers

Para garantir operação confiável em **BW 500 kHz** e recepção sensível em ambas as famílias Semtech, os drivers aplicam automaticamente as recomendações oficiais de errata:
1. **`SX1262 / SX1268` (`sx126x_driver.c`):**
   - **Datasheet Seção 15.1 (*Modulation Quality with 500 kHz LoRa Bandwidth*):** limpa o bit 2 do registrador `0x0889` sempre que `BW == 500 kHz` e o restaura nas demais larguras.
   - **Boosted RX Gain:** grava `0x96` no registrador `0x08AC`, melhorando a sensibilidade em até `~2–3 dB`.
   - **Calibração de Imagem (`CalibrateImage 0x98`):** calibra `0xE1..0xE9` para `902–928 MHz` ou `0x6B..0x6F` para `430–440 MHz`.
2. **`SX1276 / SX1278` (`sx127x_driver.c`):**
   - **Errata Semtech Seção 2.1 (*Sensitivity Optimization with a 500 kHz Bandwidth*):** configura `RegHighBWOptimize1 (0x36) = 0x02` e `RegHighBWOptimize2 (0x3A) = 0x64` (em `915 MHz`) ou `0x7F` (em `433 MHz`).
   - **FIFO Unificada de 255 Bytes:** define `RegFifoTxBaseAddr = 0x00` e `RegFifoRxBaseAddr = 0x00` em operação half-duplex, liberando os 255 bytes completos de payload.

---

## 4. Comandos de Compilação ESP-IDF por Placa

```bash
# 1. Heltec WiFi LoRa 32 V4 (Target padrão)
idf.py set-target esp32s3
idf.py build

# 2. Heltec WiFi LoRa 32 V3
idf.py -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.heltec_v3" set-target esp32s3
idf.py build

# 3. Heltec WiFi LoRa 32 V2 / ESP32 + SX1276 (915 MHz)
idf.py -DSDKCONFIG_DEFAULTS="sdkconfig.heltec_v2_sx1276" set-target esp32
idf.py build

# 4. Bancada 433 MHz (ESP32 + RA-02 SX1278)
idf.py -DSDKCONFIG_DEFAULTS="sdkconfig.bench_433_ra02" set-target esp32
idf.py build
```
