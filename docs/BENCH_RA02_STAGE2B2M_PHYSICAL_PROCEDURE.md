# Procedimento físico futuro — Etapa 2B.2M DATA/ACK

Este roteiro serve para repetição controlada de uma sessão de bancada
explicitamente autorizada. A primeira sessão passou em 17/11/2026; veja o
[relatório físico e logs](BENCH_RA02_STAGE2B2M_PHYSICAL_RUN_2026-11-17.md).
Na validação de software anterior **não houve gravação nem transmissão RF**.
O perfil LoRa reutiliza o ensaio físico já validado: 433,920 MHz,
BW125 kHz, SF7, CR4/5 e CRC. O driver experimental existente usa PA_BOOST
nominal de +2 dBm; isso não é potência conduzida nem EIRP medida. Não altere
esse perfil durante a sessão descrita.

## Nós e perfis

| Nó | Placa | ID | Perfil | USB físico anteriormente confirmado |
|---|---|---:|---|---|
| NODE_A | ESP32-WROOM-32D | 1 | `sdkconfig.bench-node-a-data-ack.defaults` | `/dev/serial/by-path/*usb-0:4*` |
| NODE_B | ESP32 DevKit V1 | 2 | `sdkconfig.bench-node-b-data-ack.defaults` | `/dev/serial/by-path/*usb-0:1*` |

Confirme novamente os symlinks físicos antes de gravar; não suponha que os
nomes de porta `ttyUSB` não mudaram:

```bash
ls -l /dev/serial/by-path/
```

Copie o caminho completo mostrado para cada adaptador e atribua:

```bash
export PORT_NODE_A='/dev/serial/by-path/<symlink usb-0:4 do WROOM>'
export PORT_NODE_B='/dev/serial/by-path/<symlink usb-0:1 do DevKit>'
```

## Ambiente e builds

```bash
cd /home/leofernandesc/LoRa-TvBox
export IDF_PATH="$HOME/.espressif/v5.5.6/esp-idf"
export IDF_TOOLS_PATH="$HOME/.espressif/lora-v5.5.6"
source "$IDF_PATH/export.sh"
idf.py --version

idf.py -B build/2b2m-node-a-data-ack \
  -D "SDKCONFIG=$PWD/build/2b2m-node-a-data-ack/sdkconfig" \
  -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-a-data-ack.defaults" \
  -D IDF_TARGET=esp32 build

idf.py -B build/2b2m-node-b-data-ack \
  -D "SDKCONFIG=$PWD/build/2b2m-node-b-data-ack/sdkconfig" \
  -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-b-data-ack.defaults" \
  -D IDF_TARGET=esp32 build
```

Cada nó tem diretório build e `sdkconfig` próprios. Confirme papel, ID, target,
flash de 4 MB e opção experimental DATA/ACK antes de usar as imagens.

## Gravação e execução

Os comandos abaixo gravam firmware e devem ser executados somente quando a
gravação estiver autorizada para esta etapa. Não use `erase_flash`.

Terminal A / NODE_A:

```bash
idf.py -B build/2b2m-node-a-data-ack -p "$PORT_NODE_A" -b 115200 flash monitor
```

Terminal B / NODE_B:

```bash
idf.py -B build/2b2m-node-b-data-ack -p "$PORT_NODE_B" -b 115200 flash monitor
```

Deixe os dois monitores ativos e confirme que ambos inicializaram, leram
`RegVersion=0x12` e estão recebendo no perfil LoRa já validado. Nenhum nó deve
transmitir no boot. Na sequência:

1. Digite `ARM` uma vez no monitor de NODE_B/ID 2.
2. Após o log de autorização, digite `START` uma vez no monitor de NODE_A/ID 1.
3. Não envie comandos adicionais nem reinicie os nós durante a troca.

## Evidência esperada

- NODE_A: `SESSION START: one DATA message_id=(1,1)`; FIFO e `TxDone` físicos;
  depois `PHYSICAL RxDone: ACK VALID peer=2 for_message_id=(1,1)` e sessão
  encerrada.
- NODE_B: `PHYSICAL RxDone: DATA VALID peer=1 message_id=(1,1)` com destino 2,
  conteúdo `LTV2B2M:HELLO`, 26 bytes e CRC válido; depois ACK único e `TxDone`.
- Sem retry, sem segunda confirmação em duplicata, e retorno dos dois rádios a
  RX/standby conforme o driver.

Um TxDone isolado não demonstra entrega. Um ACK válido comprova apenas a
recepção e validação em RAM da DATA pelo NODE_B, não armazenamento persistente.
RSSI/SNR devem ser copiados dos logs observados, nunca inventados. Se houver
falha, registrar o primeiro estado que divergiu e não aumentar a potência nem
repetir automaticamente.
