# LoRa-TvBox — Rede DTN Móvel em Rajadas (Heltec LoRa V4/V3/V2 & Bancada 433 MHz + TV Box)

Implementação completa da arquitetura **LoRa/DTN (Delay-Tolerant Networking)** orientada a **aproveitar ao máximo cada janela de contato móvel**, integrando **TV Boxes recondicionadas (Armbian Linux + SQLite WAL)** a módulos LoRa baseados em **ESP-IDF**.

## 1. Placas e Perfis RF Suportados

O projeto tem como **target principal a Heltec WiFi LoRa 32 V4**, mantendo abstração de hardware (`components/lora_hal`) parametrizável para placas irmãs e bancada **433 MHz**:

| Perfil / Preset | Chipset & Rádio | Banda Padrão | Configuração de Rajada Alvo | Arquivo `sdkconfig` |
|---|---|---|---|---|
| **Heltec WiFi LoRa 32 V4 (Padrão)** | `ESP32-S3` + `SX1262` + Front-End PA | **915–928 MHz** | **BW 500 kHz, SF7, CR 4/5**, Explicit, CRC On, 255 B | `sdkconfig.defaults` |
| **Heltec WiFi LoRa 32 V3** | `ESP32-S3` + `SX1262` | **915–928 MHz** | **BW 500 kHz, SF7, CR 4/5**, Explicit, CRC On, 255 B | `sdkconfig.heltec_v3` |
| **Heltec WiFi LoRa 32 V2 / RFM95** | `ESP32` + `SX1276` | **915–928 MHz** | **BW 500 kHz, SF7, CR 4/5**, Explicit, CRC On, 255 B | `sdkconfig.heltec_v2_sx1276` |
| **Bancada 433 MHz (RA-02 / SX1278)** | `ESP32` + `SX1278` (ou `SX1268`) | **433,05–434,79 MHz** | **BW 500 kHz** (ou 250/125 kHz), **SF7, CR 4/5**, 255 B | `sdkconfig.bench_433_ra02` |

## 2. Sequência do Protocolo de 5 Estágios (`components/dtn_protocol`)

1. **Discovery (`LTV_PKT_BEACON`):** identificação rápida de nós próximos, papel (`BOAT` ou `GATEWAY`), contagem de urgência, *digest* de inventário de 32 bits e suporte a escalonamento de porta pelo Gateway.
2. **Handshake (`LTV_PKT_HS_OFFER` / `LTV_PKT_HS_ACCEPT`):** negociação de canal ortogonal de dados, perfil RF inicial e troca de **Inventário Compacto** (*Contiguous Watermarks* + **Filtro de Bloom de 512 bits**) para nunca retransmitir pacotes que o vizinho já possui.
3. **Data Burst (`LTV_PKT_DATA_BURST`):** transferência contínua de até **32 pacotes de 255 bytes** por rajada (~99,9 ms por pacote cheio em SF7/BW500), com verificação prévia de canal via **CAD** (*Channel Activity Detection*), **4 filas de prioridade** (mensagens pequenas/urgentes primeiro) e **fragmentação automática** para mensagens grandes.
4. **Selective ACK (`LTV_PKT_SACK`):** confirmação em quadro único com **bitmap de 32 bits** (`rx_bitmap`), métricas `RSSI`/`SNR` para **adaptação dinâmica de SF, BW e potência (ADR)**, e tag MAC autenticada por PSK.
5. **Store-Carry-Forward (`dtn_bundle_store` + `tvbox_daemon`):** replicação multi-salto entre embarcações (mantendo cópia local após SACK de barco) e expurgo seguro apenas mediante **`GATEWAY_CUSTODY` SACK autenticado** após persistência durável no Gateway.

## 3. Truncamento Binário de GPS e Sensores (`components/telemetry_codec`)

Projetado para os sensores do protótipo (**GPS, DHT11, MQ-7 e MQ-135**):
- **Amostra autônoma:** truncada de ~128 bytes (JSON) para **18 bytes** em ponto fixo (precisão GPS `< 1,7 m` na Bacia Amazônica, temperatura em passos de `0,25 °C`, umidade `1%`, `CO` 10 bits, `CO₂` 12 bits).
- **Bloco Delta (`Telemetry Chunk`):** empacota **1 âncora (18 B) + até 31 leituras delta (7 B cada) = 32 leituras completas em 237 bytes** dentro de um único pacote LoRa de 255 bytes!

## 4. Documentação Técnica (`docs/`)

| Documento | Conteúdo |
|---|---|
| **[Arquitetura do Sistema (v2.0)](docs/ARCHITECTURE.md)** | Visão fim-a-fim, diagramas de blocos TV Box ↔ ESP32, topologia fluvial e evolução frente ao protótipo do artigo PDF |
| **[Especificação Binária do Protocolo DTN](docs/PROTOCOL.md)** | Layout byte a byte dos 5 estágios (`BEACON`, `HS_OFFER`/`ACCEPT`, `DATA_BURST`, `SACK`), Bloom Filter de 512 bits, ADR e prioridades |
| **[Truncamento e Compressão de Sensores](docs/TELEMETRY_COMPRESSION.md)** | Quantização em ponto fixo de 18 B e blocos delta de 7 B/amostra para **GPS, DHT11, MQ-7 e MQ-135** |
| **[Hardware, Pinagem e Perfis RF](docs/HARDWARE_AND_RF.md)** | Tabelas de GPIO/SPI para **Heltec V4, V3, V2 e RA-02 433 MHz**, plano ANATEL `915–928 MHz` e erratas Semtech para `BW 500 kHz` |
| **[Daemon da TV Box e Ponte COBS](docs/TVBOX_DAEMON.md)** | Esquema SQLite (`WAL`), quadro serial `COBS + CRC16-CCITT` (`921.600 bps`) e configuração `systemd` no Armbian Linux |
| **[Simulações de Rede e Testes](docs/SIMULATION_AND_TESTS.md)** | Modelo físico de propagação fluvial, benchmarks comparativos (`915 MHz` vs `433 MHz` vs legado) e execução das suítes C e Python |
| **[Revisão Histórica do Legado](docs/LEGACY_REVIEW.md)** | Notas de análise conceitual do protótipo anterior |

### Resultados Visuais de Co-Simulação (`SimPy` + Código C Nativo)

![Varredura de Janela de Contato RF](docs/assets/sim_contact_window_sweep.png)

![Desempenho por Perfil de Embarcação Amazônica](docs/assets/sim_boat_speeds_amazon.png)

## 5. Estrutura de Diretórios

- `components/lora_hal/` — HAL unificado e drivers `SX1262/SX1268` (incluindo correção de modulação 500 kHz `0x0889` e FEM da Heltec V4), `SX1276/SX1278` (incluindo Errata 2.1 para 500 kHz `0x36`/`0x3A`) e meio RF virtual.
- `components/telemetry_codec/` — Codec bit-packed de 18 B e compressor delta de 7 B/amostra.
- `components/dtn_protocol/` — Serialização binária, Bloom filter, fragmentação/remontagem, prioridades, ADR e máquina de estados de 5 fases.
- `components/tvbox_bridge/` — Ponte serial de alta velocidade (`921600 bps`) usando **COBS + CRC16-CCITT**.
- `tvbox_daemon/` — Daemon Python + **SQLite (modo WAL)** para a TV Box recondicionada (Armbian).
- `sim/` — Simulador de rede móvel LoRa/DTN comparando o protocolo legado do artigo, envio ingênuo e rajadas com SACK/ADR em 915 MHz e 433 MHz.
- `tests/` — Suítes automatizadas de testes em host C (`tests/host/`) e Python (`tests/test_python_suite.py`).

## 6. Como Compilar, Testar e Rodar Simulações

### Testes em Host C (CMake + Ninja / GCC / Clang / MSVC)
```bash
cmake -S tests/host -B build_host
cmake --build build_host
./build_host/test_lora_dtn_host
```

### Testes do Daemon TV Box (SQLite + COBS + Codec) e Simulador de Rede
```bash
python -m unittest discover -s tests -p "test_*.py" -v
python -m sim.run_simulations
```

### Build ESP-IDF para Placas Físicas
```bash
# Target padrão: Heltec WiFi LoRa 32 V4 (915-928 MHz, BW 500 kHz, SF7)
idf.py set-target esp32s3
idf.py build

# Alternativa: Bancada 433 MHz (ESP32 + RA-02 SX1278)
idf.py -DSDKCONFIG_DEFAULTS="sdkconfig.bench_433_ra02" set-target esp32
idf.py build
```
