# Arquitetura do Sistema LoRa-TvBox DTN (v2.0)

## 1. Visão Geral e Objetivo

O **LoRa-TvBox** é uma arquitetura de comunicação oportunista **DTN (*Delay-Tolerant Networking*) sobre LoRa P2P** projetada para rios amazônicos e regiões desconectadas, combinando:
- **Sustentabilidade (Circularidade de E-waste):** reaproveitamento de **TV Boxes descaracterizadas** rodando **Armbian Linux + SQLite (modo WAL)** como servidores locais resilientes de armazenamento em massa (*Data Mules*).
- **Máxima Vazão por Janela de Contato:** em redes móveis aquaviárias, dois barcos cruzando em sentidos opostos dispõem de dezenas de segundos de enlace útil. Em vez de economizar pacotes enviando um registro por vez, o sistema opera em **rajadas contínuas (*Data Bursts*) de até 255 bytes por pacote** em **BW 500 kHz / SF7 / CR 4/5** (~21,87 kbps, ~99,9 ms por pacote cheio), confirmadas de uma só vez via **Selective ACK por bitmap**.

---

## 2. Topologia da Rede

```mermaid
flowchart LR
    subgraph River["Calha Fluvial (Sem Internet)"]
        B1["Embarcação A\n(TV Box + Heltec V4 + Sensores)"]
        B2["Embarcação B\n(TV Box + Heltec V4 + Sensores)"]
        B3["Embarcação C\n(TV Box + Heltec V4 + Sensores)"]
        B1 <==>|"Rajada LoRa P2P\n255B + SACK Bitmap"| B2
        B2 <==>|"Store-Carry-Forward\nMulti-salto"| B3
    end

    subgraph Shore["Portos / Comunidades"]
        GW1["Gateway Terrestre 1\n(Heltec V4 + TV Box/Linux)"]
        GW2["Gateway Terrestre 2\n(Heltec V4 + TV Box/Linux)"]
    end

    CLOUD[("Servidor Central\nConsolidação & Deduplicação")]

    B2 ==>|"Upload Confirmado\n(Custódia Autenticada)"| GW1
    B3 ==>|"Upload Confirmado\n(Custódia Autenticada)"| GW2
    GW1 -->|"Fila Persistente\nInternet"| CLOUD
    GW2 -->|"Fila Persistente\nInternet"| CLOUD
```

### Papéis dos Nós
1. **Embarcação Móvel (`LTV_ROLE_BOAT_MOBILE`):** coleta leituras ambientais georreferenciadas (**GPS, DHT11, MQ-7 e MQ-135**), comprime-as em blocos binários, troca acervos bidirecionalmente com qualquer outra embarcação encontrada e carrega dados próprios e de terceiros até encontrar um Gateway.
2. **Gateway Fixo Terrestre (`LTV_ROLE_GATEWAY_FIXED`):** instalado em portos ou margens com conectividade (satélite/fibra/rádio). Recebe todo o acervo dos barcos, grava de forma durável no SQLite local e emite um **`SACK` autenticado com flag `GATEWAY_CUSTODY`**, única condição que autoriza o barco a expurgar os registros confirmados.

---

## 3. Arquitetura Interna do Nó (TV Box + Módulo LoRa ESP32)

Diferentemente do protótipo inicial em PDF (que usava Wi-Fi + requisições HTTP JSON síncronas a cada pacote LoRa), a versão 2.0 separa estritamente o **tempo real de rádio** (ESP-IDF em C) da **persistência massiva** (TV Box Linux em Python/SQLite), interligados por um barramento serial binário de alta velocidade (**921.600 bps com framing COBS + CRC16-CCITT**):

```mermaid
flowchart TB
    subgraph TVBox["TV Box Recondicionada (Armbian Linux)"]
        SQLITE[("SQLite3 (WAL)\n- dtn_bundles\n- environmental_readings")]
        DAEMON["tvbox_daemon (Python)\n- Filas de Prioridade P0..P3\n- Reassembly Multi-Fragmento\n- Descompactação Automática"]
        SQLITE <--> DAEMON
    end

    subgraph ESP32["Controlador LoRa (Heltec V4 / V3 / V2 / RA-02)"]
        BRIDGE["tvbox_bridge\nCOBS + CRC16 UART"]
        STORE["Hot Bundle Store (RAM)\n- Watermarks Contíguos\n- Filtro de Bloom 512 bits\n- Fragmentador <= 240B"]
        FSM["dtn_session_fsm\n1. Discovery\n2. Handshake\n3. Data Burst (32 pkts)\n4. Selective ACK\n5. ADR (SF/BW/TX Power)"]
        CODEC["telemetry_codec\n18B Single / 7B Delta"]
        HAL["lora_hal\nSX1262 / SX1268 / SX1276 / SX1278\nCAD + 500 kHz Workarounds"]

        BRIDGE <--> STORE
        CODEC --> STORE
        STORE <--> FSM
        FSM <--> HAL
    end

    DAEMON <==>|"UART / USB-CDC 921600 bps\nQuadros COBS < 3 ms"| BRIDGE
    HAL <==>|"RF 915-928 MHz (ou 433 MHz)"| ANT(("Antena Externa"))
```

### Mapeamento dos Módulos de Código

| Diretório | Linguagem | Responsabilidade Principal |
|---|---|---|
| [`components/lora_hal/`](../components/lora_hal/) | C (ESP-IDF / Host) | Abstração de hardware para `SX1262/SX1268` (Heltec V4/V3), `SX1276` (Heltec V2), `SX1278` (RA-02 433 MHz), CAD, ToA exato e canal RF virtual |
| [`components/telemetry_codec/`](../components/telemetry_codec/) | C (ESP-IDF / Host) | Quantização em ponto fixo (18 B) e compressão por blocos delta (7 B/amostra) dos sensores GPS, DHT11, MQ-7 e MQ-135 |
| [`components/dtn_protocol/`](../components/dtn_protocol/) | C (ESP-IDF / Host) | Serialização binária (`dtn_wire`), armazenamento/prioridades/fragmentação (`dtn_bundle_store`) e FSM de 5 fases + ADR (`dtn_session_fsm`) |
| [`components/tvbox_bridge/`](../components/tvbox_bridge/) | C (ESP-IDF / Host) | Framing binário `COBS + CRC16-CCITT` livre de bytes nulos para comunicação determinística ESP32 ↔ TV Box |
| [`main/`](../main/) | C (ESP-IDF) | Inicialização FreeRTOS/NVS, leitura das opções `Kconfig` e laço cooperativo Rádio + UART TV Box |
| [`tvbox_daemon/`](../tvbox_daemon/) | Python 3 | Serviço Linux da TV Box com banco SQLite WAL, decodificador espelhado de sensores e gerenciador de custódia |
| [`sim/`](../sim/) | Python 3 | Simulador de propagação fluvial, janelas móveis de contato e contenção multi-barco em portos |
| [`tests/`](../tests/) | C & Python | Testes unitários e de integração fim-a-fim multi-salto compiláveis no host |

---

## 4. Evolução em Relação ao Protótipo Legado (Artigo PDF)

| Dimensão | Protótipo Legado (PDF) | Arquitetura Implementada (v2.0) |
|---|---|---|
| **Framework MCU** | Arduino (`LoRa.h` + `ArduinoJson`) | **ESP-IDF nativo** modular e testável em host |
| **Ponte ESP32 ↔ TV Box** | Wi-Fi HTTP REST (`/data`, `/get_data_for`) | **UART/USB-CDC 921.600 bps binário (COBS + CRC16)** |
| **Codificação de Sensores** | JSON textual (~128 B por leitura) | **Ponto fixo 18 B + Bloco Delta 7 B** (~32 leituras em 237 B) |
| **Controle de Enlace** | Stop-and-Wait (1 pacote $\rightarrow$ 1 ACK) | **Rajada de até 32 pacotes de 255 B $\rightarrow$ 1 Selective ACK (bitmap)** |
| **Prevenção de Duplicatas** | Heurística cega no servidor HTTP | **Watermarks contíguos + Filtro de Bloom de 512 bits no Handshake** |
| **Adaptação de Rádio** | SF/BW estáticos | **ADR Oportunista** (ajusta SF, BW e potência via RSSI/SNR do SACK) |
| **Política de Exclusão** | Risco de exclusão prematura entre nós | **Retenção multi-salto; expurgo exclusivo com SACK autenticado de Gateway** |
