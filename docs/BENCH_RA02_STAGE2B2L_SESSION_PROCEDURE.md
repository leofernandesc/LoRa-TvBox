# Etapa 2B.2L — procedimento curto de bancada

Este procedimento executa uma sessão controlada: NODE_B recebe `ARM`, NODE_A
recebe `START`; há no máximo um PING e um PONG, sem retry. Ela passou uma vez
em hardware físico em 17/11/2026; veja o [relatório e logs seriais]
(BENCH_RA02_STAGE2B2L_FIRST_PHYSICAL_SESSION_2026-11-17.md). Execute-a
novamente apenas quando a operação RF estiver permitida e sob supervisão. O
perfil padrão continua com TX bloqueado.

## Configurar e compilar

No checkout `feature/ra02-esp32-bench`:

```bash
set -euo pipefail
cd /home/leofernandesc/LoRa-TvBox
export IDF_PATH="$HOME/.espressif/v5.5.6/esp-idf"
export IDF_TOOLS_PATH="$HOME/.espressif/lora-v5.5.6"
source "$IDF_PATH/export.sh"
idf.py --version

idf.py -B build/2b2l-node-a-session \
  -D "SDKCONFIG=$PWD/build/2b2l-node-a-session/sdkconfig" \
  -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-a-session.defaults" \
  -D IDF_TARGET=esp32 build

idf.py -B build/2b2l-node-b-session \
  -D "SDKCONFIG=$PWD/build/2b2l-node-b-session/sdkconfig" \
  -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-b-session.defaults" \
  -D IDF_TARGET=esp32 build
```

Esses perfis manuais são separados dos perfis padrão e do PING legado. Os
comandos de flash abaixo selecionam somente os diretórios `*-session`.

## Identificar, gravar e abrir os monitores

Confirme os links existentes antes de usar a correspondência histórica:

```bash
set -euo pipefail
ls -l /dev/serial/by-path/
PORT_A="$(find /dev/serial/by-path -maxdepth 1 -type l -name '*usb-0:4*' -print -quit)"
PORT_B="$(find /dev/serial/by-path -maxdepth 1 -type l -name '*usb-0:1*' -print -quit)"
test -n "$PORT_A" && test -c "$(readlink -f "$PORT_A")"
test -n "$PORT_B" && test -c "$(readlink -f "$PORT_B")"
printf 'NODE_A=%s\nNODE_B=%s\n' "$PORT_A" "$PORT_B"
```

Confirme visualmente que `usb-0:4` continua sendo WROOM/NODE_A e `usb-0:1`
DevKit/NODE_B. Em seguida:

```bash
set -euo pipefail
PORT_A="$(find /dev/serial/by-path -maxdepth 1 -type l -name '*usb-0:4*' -print -quit)"
PORT_B="$(find /dev/serial/by-path -maxdepth 1 -type l -name '*usb-0:1*' -print -quit)"
idf.py -B build/2b2l-node-a-session -p "$PORT_A" flash
idf.py -B build/2b2l-node-b-session -p "$PORT_B" flash
```

Abra um terminal por nó:

```bash
# Terminal NODE_B
PORT_B="$(find /dev/serial/by-path -maxdepth 1 -type l -name '*usb-0:1*' -print -quit)"
idf.py -B build/2b2l-node-b-session -p "$PORT_B" monitor
```

```bash
# Terminal NODE_A
PORT_A="$(find /dev/serial/by-path -maxdepth 1 -type l -name '*usb-0:4*' -print -quit)"
idf.py -B build/2b2l-node-a-session -p "$PORT_A" monitor
```

Com os dois monitores abertos, reinicie ambos pelos botões EN/RESET. Aguarde
em ambos a confirmação `RX continuous ready`. No monitor de NODE_B, envie
`ARM` e pressione Enter; espere `RESPONDER ARMED`. Logo depois, no monitor de
NODE_A, envie `START` e pressione Enter. Não envie `PING`: ele é apenas o
comando do firmware legado. `ABORT` encerra manualmente a sessão sem iniciar
outra tentativa. `Ctrl+]` fecha o monitor do `idf.py`.

## Evidência esperada

- NODE_A: `PHYSICAL TxDone: type=PING bytes=19 seq=1` e, se a sessão passar,
  `PHYSICAL RxDone: PONG VALID peer=2 seq=1 bytes=19 crc=OK`, com RSSI/SNR do
  receptor.
- NODE_B: `PHYSICAL RxDone: PING VALID peer=1 seq=1 bytes=19 crc=OK`, depois
  `PHYSICAL TxDone: type=PONG bytes=19 seq=1`.
- Ambos encerram a sessão e retornam o rádio a standby no fechamento do app.
  A confirmação de `TxDone` sem o `RxDone` válido do par não é PASS de enlace.

Salve os dois logs completos em `docs/bench-runs/` e atualize o relatório de
execução somente com eventos observados em placa. Não atribua RSSI/SNR
simulados como medição física.
