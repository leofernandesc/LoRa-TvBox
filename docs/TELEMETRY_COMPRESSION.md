# Truncamento Binário e Compressão Delta de Sensores e GPS

Implementação de referência:
- C (ESP-IDF / Host): [`telemetry_codec.h`](../components/telemetry_codec/include/telemetry_codec.h) e [`telemetry_codec.c`](../components/telemetry_codec/telemetry_codec.c)
- Python (TV Box Daemon): [`telemetry_codec.py`](../tvbox_daemon/telemetry_codec.py)

---

## 1. Motivação: Sensores Físicos vs Desperdício de Bytes

O protótipo original do artigo utiliza quatro fontes de dados em cada embarcação:
1. **Módulo GPS (`TinyGPS++`):** Latitude, Longitude, Velocidade e Horário UTC (erro horizontal típico de módulos NEO-6M/8M: `~2,5 metros`).
2. **DHT11:** Temperatura ambiente (`0..50 °C`, exatidão `±2 °C`) e Umidade Relativa (`20..90%`, exatidão `±5%`).
3. **MQ-7:** Monóxido de Carbono — $CO$ (`10..1000 ppm`).
4. **MQ-135:** Qualidade do Ar / $CO_2$ equivalente (`10..2000+ ppm`, ar limpo `~420 ppm`).

Em JSON textual (`{"node":2,"seq":1000,"ts":1767229200,"lat":-3.119027,"lon":-60.021731,"spd":28,"temp":30.5,"hum":78,"co":14,"co2":420}`), **uma única leitura consome ~120 a 135 bytes**. Com quantização em ponto fixo alinhada à resolução física real dos sensores, reduzimos isso sem perda científica relevante:
- **Registro Autônomo Isolado:** **18 bytes** (**86% de redução**).
- **Amostra Adicional em Bloco Delta (`Telemetry Chunk`):** **7 bytes** (**94% de redução**).

---

## 2. Formato do Registro Autônomo Isolado (144 bits = 18 Bytes)

Empacotado *MSB-first* a partir do bit 0:

| Bits | Largura | Campo | Domínio Codificado | Fórmula de Quantização | Resolução / Erro Máximo |
|---|---:|---|---|---|---|
| `0..7` | 8 bits | `origin_id` | `1 .. 254` | Inteiro direto | Exato |
| `8..31` | 24 bits | `sequence` | `0 .. 16.777.215` | Inteiro direto | Exato (>3 anos a 1 leitura/6 s) |
| `32..55` | 24 bits | `ts_2s` | Segundos desde `2026-01-01T00:00:00Z` | $\lfloor(t_{\text{UTC}} - 1767225600)/2\rfloor$ | Passo de `2 s` ($\pm 1\,\text{s}$) |
| `56..76` | 21 bits | `lat_q` | `[-16,0°, +6,0°]` ($\Delta = 22^\circ$) | $\text{round}\!\left(\frac{\text{lat} - (-16)}{22} \cdot (2^{21}-1)\right)$ | **`1,16 m`** (`< 2,5 m` do GPS!) |
| `77..97` | 21 bits | `lon_q` | `[-76,0°, -44,0°]` ($\Delta = 32^\circ$) | $\text{round}\!\left(\frac{\text{lon} - (-76)}{32} \cdot (2^{21}-1)\right)$ | **`1,69 m`** no Equador |
| `98..103` | 6 bits | `speed_kmh` | `0 .. 63 km/h` | $\text{round}(v_{\text{km/h}})$ | Passo de `1 km/h` |
| `104..111` | 8 bits | `temp_q` | `-10,00 .. +53,75 °C` | $\text{round}((T + 10) \times 4)$ | **`0,25 °C`** (8x mais fino que o DHT11) |
| `112..118` | 7 bits | `humidity` | `0 .. 100 % UR` | $\text{round}(\text{UR})$ | **`1 % UR`** |
| `119` | 1 bit | `gps_valid` | `0` (estimado) / `1` (fix GPS válido) | Booleano | Exato |
| `120..129` | 10 bits | `co_ppm` | `0 .. 1023 ppm` | $\text{round}(\text{CO})$ | **`1 ppm`** |
| `130..141` | 12 bits | `co2_ppm` | `0 .. 4095 ppm` | $\text{round}(\text{CO}_2)$ | **`1 ppm`** |
| `142..143` | 2 bits | `sensor_flags` | `0x01=MQ_WARMUP`, `0x02=GAS_ALERT` | Bitmask | Exato |

---

## 3. Formato do Bloco de Série Temporal (`Telemetry Chunk`)

Como os pacotes `DATA_BURST` em **BW 500 kHz / SF7** comportam até **240 bytes líquidos de carga útil** (`255 B` menos `15 B` de cabeçalho DTN), enviar apenas 18 bytes desperdiçaria espaço de quadro e preâmbulos. O `ltv_telemetry_chunk_encode` agrupa até **32 amostras consecutivas da mesma embarcação** num único bloco autossuficiente:

### Estrutura do Bloco
1. **Cabeçalho do Chunk (2 bytes):**
   - Byte `0`: `0xC1` (`LTV_TELEMETRY_CHUNK_MAGIC`)
   - Byte `1`: `sample_count` (`1 .. 32`)
2. **Amostra 0 — Âncora Completa (18 bytes):** registro autônomo de 144 bits descrito acima.
3. **Amostras $1 \dots N-1$ — Registros Delta de 56 bits (7 bytes cada):**

| Largura | Campo Delta | Faixa Suportada por Passo | Resolução |
|---:|---|---|---|
| `6 bits` | `dt_2s` (sem sinal) | `0 .. +126 segundos` desde a amostra anterior | `2 s` |
| `11 bits` | `d_lat` (com sinal, complemento de 2) | `-1024 .. +1023` unidades ($\approx \pm 1,19\,\text{km}$) | `1,16 m` |
| `11 bits` | `d_lon` (com sinal, complemento de 2) | `-1024 .. +1023` unidades ($\approx \pm 1,73\,\text{km}$) | `1,69 m` |
| `4 bits` | `d_temp` (com sinal) | `-2,00 .. +1,75 °C` por intervalo | `0,25 °C` |
| `5 bits` | `d_hum` (com sinal) | `-16 .. +15 % UR` por intervalo | `1 % UR` |
| `9 bits` | `co_div2` (sem sinal) | `0 .. 1022 ppm` absolutos | `2 ppm` |
| `10 bits` | `co2_div4` (sem sinal) | `0 .. 4092 ppm` absolutos | `4 ppm` |

> [!NOTE]
> **Ausência de deriva cumulativa (*Zero Drift*):** Tanto no codificador C quanto no codificador Python, os deltas são calculados em relação aos **inteiros já quantizados** da amostra anterior. Assim, o decodificador reconstrói exatamente os mesmos inteiros quantizados sem acumular erro de arredondamento de ponto flutuante ao longo das 32 amostras. Caso uma leitura salte fora da janela delta (ex.: barco ficou desligado por > 2 minutos), o codificador encerra o bloco atual de forma limpa e inicia o próximo pacote com uma nova âncora de 18 bytes.

### Capacidade Prática por Pacote e por Rajada
- **1 pacote LoRa (`255 B` brutos / `237 B` de chunk):** $2 + 18 + 31 \times 7 = \mathbf{237\,\text{bytes}} \implies \mathbf{32\,\text{leituras completas}}$ (`7,4 bytes/amostra`).
- **1 rajada única de 32 pacotes (~3,3 s de tempo no ar):** $32 \times 32 = \mathbf{1.024\,\text{leituras completas}}$ (mais de **8,5 horas de coleta contínua** a 1 amostra a cada 30 s transferidas em apenas 3,3 segundos!).
