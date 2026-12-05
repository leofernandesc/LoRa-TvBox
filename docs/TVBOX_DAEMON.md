# Guia do Daemon da TV Box (Armbian + SQLite WAL) e Ponte Serial COBS

Implementação de referência:
- Ponte em C (ESP32): [`tvbox_bridge.h`](../components/tvbox_bridge/include/tvbox_bridge.h) e [`tvbox_bridge.c`](../components/tvbox_bridge/tvbox_bridge.c)
- Serviço em Python (TV Box Linux): [`cobs_bridge.py`](../tvbox_daemon/cobs_bridge.py), [`sqlite_store.py`](../tvbox_daemon/sqlite_store.py) e [`daemon.py`](../tvbox_daemon/daemon.py)

---

## 1. Papel da TV Box Recondicionada na Rede DTN

Enquanto o microcontrolador ESP32 dispõe de memória limitada em SRAM/Flash e dedica-se ao determinismo do protocolo de rádio, a **TV Box com Armbian Linux** fornece:
- **Gigabytes de armazenamento eMMC/SD** com banco relacional **SQLite3 em modo `WAL` (*Write-Ahead Logging*)**, resistente a quedas abruptas de energia na embarcação.
- **Descompactação automática em segundo plano:** sempre que um pacote `Telemetry Chunk` (`0xC1`) ou amostra de `18 B` chega pelo rádio, o daemon persiste o bundle bruto para retransmissão DTN **e** extrai automaticamente todas as leituras individuais para a tabela `environmental_readings`.
- **Remontagem multi-encontro de mensagens grandes:** fragmentos (`frag_idx / frag_total`) recebidos em encontros diferentes ficam guardados no SQLite até completar todos os blocos.

---

## 2. Protocolo Serial Binário ESP32 ↔ TV Box (`COBS + CRC16`)

A ligação física recomendada é via **cabo USB (USB-CDC / CP2102 / CH340 integrado à placa Heltec)** ou UART direta (`3,3 V`) a **`921.600 bps`**, eliminando 100% da pilha Wi-Fi/HTTP legada.

### Estrutura do Quadro Serial
Antes da codificação COBS, o quadro bruto possui de `4` a `304 bytes`:

```text
+--------------+---------+-----------------------+-------------------+
| msg_type (1B)| seq (1B)| body (0 .. 300 bytes) | crc16_ccitt (2B)  |
+--------------+---------+-----------------------+-------------------+
        \_______________________ _______________________/
                                V
          Codificação COBS (sem bytes 0x00 internos) + Delimitador 0x00
```

- **Sincronização instantânea:** como o interior do quadro codificado em COBS nunca contém `0x00`, qualquer receptor ressincroniza imediatamente no próximo byte `0x00` após um ruído ou reinício de cabo.
- **Integridade:** `CRC-16/CCITT-FALSE` (`poly=0x1021`, `init=0xFFFF`) protege `msg_type`, `seq` e `body`.

### Tipos de Mensagens da Ponte

| Código | Nome | Direção | Função |
|---:|---|---|---|
| `0x01` | `MSG_PING` | TV Box $\rightarrow$ ESP32 | Heartbeat periódico (a cada `2 s`) informando que o armazenamento durável está online |
| `0x02` | `MSG_PONG` | ESP32 $\rightarrow$ TV Box | Confirmação de presença do controlador LoRa |
| `0x10` | `MSG_PUSH_TX_ITEM` | TV Box $\rightarrow$ ESP32 | Pré-carrega um bundle prioritário (`prio[1B] + payload`) na *Hot TX RAM* do ESP32 |
| `0x11` | `MSG_RX_INGEST_ITEM` | ESP32 $\rightarrow$ TV Box | Entrega pacote recebido no *Data Burst* (`origin_id, seq, frag_idx, frag_total, prio, payload`) |
| `0x12` | `MSG_STORAGE_ACK` | TV Box $\rightarrow$ ESP32 | Confirma `commit` SQLite concluído (habilita `DURABLE_TVBOX` / `GATEWAY_CUSTODY`) |
| `0x13` | `MSG_SACK_REPORT` | ESP32 $\rightarrow$ TV Box | Reporta confirmações `SACK` de vizinhos (atualiza réplicas ou marca `gateway_purged = 1`) |

---

## 3. Esquema do Banco SQLite (`tvbox_dtn.sqlite3`)

### Tabela `dtn_bundles` (Fila Persistente Store-Carry-Forward)
- Chave primária composta: `(origin_id, bundle_seq, frag_idx)` — garante deduplicação idempotente nativa via `INSERT OR IGNORE`.
- Índice de escalonamento: `(gateway_purged, priority ASC, replica_count ASC, created_at_s DESC)`.
- Controle de vizinhos: `acked_peers_csv` evita reenviar à mesma embarcação; `gateway_purged = 1` só é gravado quando `gateway_custody == True`.

### Tabela `environmental_readings` (Dados Científicos Descompactados)
Armazena cada medição decodificada com chave primária `(origin_id, sample_seq)` contendo:
`timestamp_utc`, `latitude_deg`, `longitude_deg`, `speed_kmh`, `temperature_c`, `humidity_pct`, `co_ppm`, `co2_ppm`, `gps_fix_valid` e `sensor_flags`.

---

## 4. Executando o Daemon na TV Box (Armbian Linux)

### Dependências
O daemon usa apenas a biblioteca padrão do Python 3 (`sqlite3`, `struct`, `argparse`), exigindo `pyserial` apenas ao conectar a uma porta serial física:
```bash
sudo apt update && sudo apt install -y python3 python3-serial
```

### Execução Manual
```bash
# Modo Embarcação (Data Mule / Store-Carry-Forward)
python3 -m tvbox_daemon.daemon --db /var/lib/lora-tvbox/boat.sqlite3 --serial /dev/ttyACM0 --baud 921600

# Modo Gateway Fixo Terrestre (emite confirmação de custódia final)
python3 -m tvbox_daemon.daemon --db /var/lib/lora-tvbox/gateway.sqlite3 --serial /dev/ttyACM0 --baud 921600 --gateway
```

### Exemplo de Unidade `systemd` (`/etc/systemd/system/lora-tvbox.service`)
```ini
[Unit]
Description=LoRa-TvBox DTN Store-Carry-Forward Daemon
After=network.target

[Service]
Type=simple
WorkingDirectory=/opt/LoRa-TvBox
ExecStart=/usr/bin/python3 -m tvbox_daemon.daemon --db /var/lib/lora-tvbox/dtn.sqlite3 --serial /dev/ttyACM0 --baud 921600
Restart=always
RestartSec=2

[Install]
WantedBy=multi-user.target
```
