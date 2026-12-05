# Especificação do Protocolo LoRa/DTN em Rajadas (v2.0)

Implementação de referência: [`dtn_wire.h`](../components/dtn_protocol/include/dtn_wire.h), [`dtn_wire.c`](../components/dtn_protocol/dtn_wire.c), [`dtn_bundle_store.c`](../components/dtn_protocol/dtn_bundle_store.c) e [`dtn_session_fsm.c`](../components/dtn_protocol/dtn_session_fsm.c).

---

## 1. Parâmetros Físicos e Cabeçalho Comum

### Perfil Alvo de Alta Vazão
- **Frequência Produção:** `915–928 MHz` (`CH_CTRL = 915,5 MHz`, 8 canais ortogonais de dados `916,7 .. 925,1 MHz`).
- **Frequência Bancada 433:** `433,05–434,79 MHz` (`CH_CTRL = 433,35 MHz`, `CH_DATA = 433,92 MHz`).
- **Modulação de Rajada:** `BW = 500 kHz`, `SF = 7`, `CR = 4/5`, `Explicit Header`, `CRC = Habilitado`, Preâmbulo = `8 símbolos`.
- **MTU de Rádio:** até **255 bytes** por pacote LoRa (`Time-on-Air = 99,904 ms` para 255 B).
- **Ordem de Bytes (Endianness):** *Big-Endian* (ordem de rede) em todos os campos multi-byte.

### Prefixo Comum de Todos os Quadros (2 Bytes)
| Offset | Tamanho | Campo | Valor / Descrição |
|---:|---:|---|---|
| `0` | 1 B | `magic` | `0xD7` (identificador de protocolo LoRa-TvBox DTN) |
| `1` | 1 B | `ver_type` | Bits `[7:4]` = Versão (`0x2`); Bits `[3:0]` = Tipo de pacote (`1..5`) |

Tipos definidos (`ltv_pkt_type_t`):
- `1 = LTV_PKT_BEACON` (Discovery)
- `2 = LTV_PKT_HS_OFFER` (Handshake Iniciador)
- `3 = LTV_PKT_HS_ACCEPT` (Handshake Respondedor)
- `4 = LTV_PKT_DATA_BURST` (Pacote de Dados em Rajada)
- `5 = LTV_PKT_SACK` (Selective ACK por Bitmap)

---

## 2. Sequência das 5 Fases de Comunicação

```mermaid
sequenceDiagram
    participant B as Nó B (Escuta / Beacon)
    participant A as Nó A (Iniciador)

    Note over A,B: Fase 1 — DISCOVERY (CH_CTRL)
    B->>A: BEACON (17 B: src_id, role, caps, urgent_cnt, total_cnt, inv_digest, sched_peer)

    Note over A,B: Fase 2 — HANDSHAKE & INVENTÁRIO (CH_CTRL)
    A->>B: HS_OFFER (session_id, data_ch, SF/BW/CR, Watermarks[] + Bloom[64B])
    B->>A: HS_ACCEPT (session_id, Watermarks[] + Bloom[64B])

    Note over A,B: Fase 3 — DATA BURST (Salto para CH_DATA[data_ch])
    loop slot_idx = 0 .. N-1 (até 32 pacotes de 255 B, precedido por CAD)
        A->>B: DATA_BURST (15B Header + até 240B Payload, end_of_burst no último)
    end

    Note over A,B: Fase 4 — SELECTIVE ACK (CH_DATA[data_ch])
    B->>A: SACK (21 B: rx_bitmap[32b], sack_flags, RSSI, SNR, ADR_rec, MAC_PSK)

    Note over A,B: Turno Reverso Simétrico (se B possuir dados inéditos para A)
    loop slot_idx = 0 .. M-1
        B->>A: DATA_BURST (...)
    end
    A->>B: SACK (...)

    Note over A,B: Fase 5 — STORE-CARRY-FORWARD
    Note over A,B: Retém entre barcos (incrementa réplicas) | Expurga somente com GATEWAY_CUSTODY
```

---

## 3. Formato Binário Detalhado por Pacote

### 3.1 `BEACON` — Discovery (17 Bytes, ToA ≈ 12,5 ms em SF7/BW500)
| Bytes | Campo | Tipo | Descrição |
|---:|---|---|---|
| `0..1` | `hdr` | `u8[2]` | `0xD7`, `0x21` |
| `2..3` | `src_id` | `u16` | ID único persistente do nó emissor |
| `4` | `role` | `u8` | `0 = BOAT_MOBILE`, `1 = GATEWAY_FIXED` |
| `5` | `capabilities` | `u8` | Bitmask: `0x01=BW500`, `0x02=ADR`, `0x04=FRAG`, `0x08=TVBOX_DURABLE` |
| `6` | `tx_power_dbm` | `i8` | Potência conduzida atual em dBm (permite estimar perda de percurso) |
| `7..8` | `urgent_bundles` | `u16` | Quantidade de itens `P0_URGENT` na fila |
| `9..10` | `total_bundles` | `u16` | Total de itens ativos na fila |
| `11..14` | `inventory_digest` | `u32` | Hash FNV-1a de 32 bits do inventário ativo (evita abrir sessão se idênticos!) |
| `15..16` | `scheduled_peer_id` | `u16` | ID escalonado pelo Gateway no porto (`0` = contenção aberta por CAD) |

### 3.2 `HS_OFFER` / `HS_ACCEPT` — Handshake e Inventário (79 a 151 Bytes)
| Bytes | Campo | Tipo | Descrição |
|---:|---|---|---|
| `0..1` | `hdr` | `u8[2]` | `0xD7`, `0x22` (`OFFER`) ou `0x23` (`ACCEPT`) |
| `2..3` | `src_id` | `u16` | ID de quem envia o quadro de handshake |
| `4..5` | `dst_id` | `u16` | ID do par destinatário |
| `6..7` | `session_id` | `u16` | Identificador aleatório da sessão ativa |
| `8` | `capabilities` | `u8` | Capacidades negociadas |
| `9` | `data_channel_idx` | `u8` | Índice do canal ortogonal de dados para o *Data Burst* |
| `10` | `negotiated_sf` | `u8` | Spreading Factor escolhido (`7..12`) |
| `11` | `bw_code` | `u8` | `0 = 125 kHz`, `1 = 250 kHz`, `2 = 500 kHz` |
| `12` | `cr_denom` | `u8` | Coding Rate (`5 => 4/5` .. `8 => 4/8`) |
| `13` | `max_burst_packets` | `u8` | Tamanho máximo da janela de rajada (`1..32`) |
| `14` | `watermark_count` | `u8` | Número $W \in [0, 12]$ de *watermarks* contíguos |
| `15 .. 15+6W-1` | `watermarks` | `(u16, u32)[W]` | Pares `(origin_id, contig_seq)` já recebidos sem lacunas |
| `15+6W .. +64` | `bloom` | `u8[64]` | **Filtro de Bloom de 512 bits ($k=3$ hashes)** para pacotes/fragmentos esparsos |

### 3.3 `DATA_BURST` — Transferência em Rajada (15 B Header + 0..240 B Payload = até 255 B)
| Bytes | Campo | Tipo | Descrição |
|---:|---|---|---|
| `0..1` | `hdr` | `u8[2]` | `0xD7`, `0x24` |
| `2..3` | `session_id` | `u16` | ID da sessão negociada no handshake |
| `4` | `burst_id` | `u8` | Contador sequencial da rajada na sessão |
| `5` | `slot_flags` | `u8` | Bits `[7:3]` = `slot_idx (0..31)`; Bit `[2]` = `end_of_burst`; Bits `[1:0]` = `priority (0..3)` |
| `6..7` | `origin_id` | `u16` | **ID imutável do barco criador** do dado (preservado em todos os saltos!) |
| `8..11` | `bundle_seq` | `u32` | Sequência monotônica gerada na origem |
| `12` | `frag_idx` | `u8` | Índice do fragmento (`0 .. frag_total - 1`) |
| `13` | `frag_total` | `u8` | `1` para pacote único; `2..255` para mensagens grandes fragmentadas |
| `14` | `payload_len` | `u8` | Tamanho útil em bytes (`0..240`) |
| `15..N` | `payload` | `u8[]` | Bloco compactado de sensores/GPS ou fatia de mensagem fragmentada |

### 3.4 `SACK` — Selective ACK Autenticado (21 Bytes, ToA ≈ 14 ms em SF7/BW500)
| Bytes | Campo | Tipo | Descrição |
|---:|---|---|---|
| `0..1` | `hdr` | `u8[2]` | `0xD7`, `0x25` |
| `2..3` | `session_id` | `u16` | Sessão correspondente |
| `4..5` | `responder_id` | `u16` | ID do nó receptor que está confirmando a rajada |
| `6` | `burst_id` | `u8` | ID da rajada confirmada |
| `7` | `sack_flags` | `u8` | `0x01=VOLATILE`, `0x02=DURABLE_TVBOX`, `0x04=GATEWAY_CUSTODY`, `0x08=TURN_HANDOFF`, `0x10=DONE` |
| `8..11` | `rx_bitmap` | `u32` | **Bitmap de 32 bits:** bit `k = 1` confirma recepção íntegra do `slot_idx = k` |
| `12..13` | `last_rssi_dbm` | `i16` | RSSI medido pelo receptor no último pacote da rajada |
| `14` | `last_snr_db` | `i8` | SNR em dB medido pelo receptor |
| `15` | `rec_bw_sf` | `u8` | Bits `[7:6]` = BW recomendada; Bits `[3:0]` = SF recomendado pelo ADR |
| `16` | `rec_tx_dbm` | `i8` | Potência TX recomendada para a próxima rajada |
| `17..20` | `auth_mac_tag` | `u32` | Tag MAC derivada da `network_psk` sobre `(session_id, responder_id, burst_id, sack_flags, rx_bitmap)` |

---

## 4. Otimizações de Rede Implementadas

1. **Supressão de Duplicatas em Duas Camadas (`ltv_store_plan_burst`):**
   - Antes de montar qualquer rajada, o transmissor testa cada item contra os *Watermarks* contíguos e o Filtro de Bloom de 512 bits recebidos no Handshake, além do registro local `last_acked_peer`.
2. **Escalonamento Estrito por Prioridade e Tamanho (`item_is_better`):**
   - Ordem de transmissão: `P0_URGENT` (alertas/emergências, ordenados do **menor para o maior** payload) $\rightarrow$ `P1_TELEMETRY_RECENT` $\rightarrow$ `P2_TELEMETRY_BULK` $\rightarrow$ `P3_LARGE_FRAGMENT`.
   - Dentro da mesma classe de telemetria, prioriza **itens com menor contagem de réplicas na rede** (acelerando a disseminação de dados raros) e **timestamps mais recentes**.
3. **Fragmentação e Remontagem Transparentes (`ltv_store_enqueue_bundle`):**
   - Qualquer mensagem maior que `240 bytes` é fatiada automaticamente em fragmentos numerados (`frag_idx / frag_total`), transmitida em rajadas (podendo cruzar múltiplos encontros) e remontada de forma idempotente no destino.
4. **Adaptação Dinâmica de Enlace — ADR Oportunista (`ltv_adr_recommend`):**
   - `SNR >= -4 dB` e `RSSI >= -106 dBm` e `perda <= 15%`: opera em **BW 500 kHz / SF7 / CR 4/5** (reduzindo potência para `10 dBm` se `RSSI > -72 dBm`).
   - `-10 dB <= SNR < -4 dB`: migra para **SF8** com ganho extra de potência.
   - `SNR < -10 dB` ou perda elevada: recua para **SF9 / BW 250 kHz (ou 125 kHz em 433 MHz) / CR 4/6** na potência máxima permitida pela placa.
5. **Prevenção de Colisões Multi-Nó:**
   - Execução de **CAD (*Channel Activity Detection*)** antes de beacons, handshakes e rajadas + **desvio para canais de dados ortogonais (`CH_DATA[session_hash % N]`)**, liberando o canal de descoberta para outros barcos.
