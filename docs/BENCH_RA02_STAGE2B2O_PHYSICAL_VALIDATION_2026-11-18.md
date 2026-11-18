# Etapa 2B.2O — validação física da persistência NVS

**Data:** 18/11/2026 (America/Manaus)

**Branch/commit de firmware:** `feature/ra02-esp32-bench` / `0dfff0c481df9ca17bc02a6c106016fdb01a3eb3`
**Resultado:** **PASS** para recuperação após reset, continuidade do identificador e recuperação após ciclo normal de alimentação. Nenhum comando de transmissão foi usado.

## Montagem e imagem

- Nó validado: NODE_A, ESP32-WROOM-32D, `node_id=1`, perfil experimental de fila NVS, destino configurado 2.
- Rádio: RA-02/SX1278; manteve RX contínuo de bancada. Nenhuma transmissão LoRa ocorreu.
- ESP-IDF v5.5.6, target `esp32`, flash de 4 MB. Imagem `lora_tvbox_ra02_bench.bin`, versão de app `0dfff0c`.
- SHA-256 da imagem: `48b42ee0577b5d02853ccccfd5389da244d7a8324220a868dbc7a86750bfa4c5`.
- SHA-256 do ELF: `4cf778b97ec60c1539e99a8d65dae3f3498f0fc2b77a8a6c2685a9205682b883`.
- A porta confirmada após a reconexão foi `/dev/serial/by-path/pci-0000:00:14.0-usb-0:1:1.0-port0` (`/dev/ttyUSB1`), atribuída ao WROOM pela ordem de conexão previamente confirmada. O CP2102 e o identificador de silício ESP32-D0WD-V3, isoladamente, não distinguem o modelo da placa.

O `app-flash` foi concluído e verificou o hash da gravação. A única faixa apagada/escrita pela operação foi `0x10000..0x4dfff`, da aplicação. A tabela de partições do firmware mostra NVS em `0x9000`, tamanho `0x6000`; a NVS e a tabela de partições não foram gravadas. Não foi executado `erase_flash`, não foram alterados eFuses e a aplicação não chama `nvs_flash_erase`.

## Resultados observados

### 1. Estado inicial e criação

No primeiro boot, o serviço informou `NVS queue snapshot absent; initialized empty queue (no existing data overwritten)`. O `LIST` inicial confirmou `count=0`, portanto não foi necessário apagar ou substituir snapshot preexistente.

Foram enviados dois comandos `ADD`. O firmware confirmou os commits NVS antes de anunciar sucesso:

| ID | Destino | Estado | Tamanho |
|---|---:|---|---:|
| `(1,1)` | 2 | `PENDING` | 14 bytes |
| `(1,2)` | 2 | `PENDING` | 14 bytes |

O conteúdo experimental é o valor fixo `LTV2B2N:QUEUED` (14 bytes). O firmware não imprime os bytes do conteúdo em `LIST`/`STATUS`; assim, não houve comparação visual do payload byte a byte. O snapshot foi aceito pelo carregador após reinicializações, incluindo suas validações de formato e CRC, e o comprimento permaneceu 14 bytes.

### 2. Reset normal

Foi solicitado reset do NODE_A pelo monitor serial. No boot seguinte, o log apresentou `NVS queue restored: count=2 next_sequence=3`. `LIST`, `STATUS 1` e `STATUS 2` mostraram novamente os IDs `(1,1)` e `(1,2)`, destino 2, estado `PENDING` e `content_len=14`.

### 3. Continuidade de sequência

Após o reset, um novo `ADD` foi confirmado como persistido e criou `(1,3)`, sem reutilizar IDs. `LIST` indicou `count=3`, com `(1,1)`, `(1,2)` e `(1,3)` todos `PENDING`.

### 4. Ciclo normal de alimentação

O cabo USB do WROOM foi desconectado e reconectado uma vez, por ação do operador; o DevKit não foi usado no ensaio. Após a reconexão, o caminho físico voltou a aparecer em `/dev/serial/by-path/`. A primeira sessão do monitor teve uma desconexão serial e não guardou um boot legível. Em seguida, `idf.py monitor` foi reaberto no caminho físico confirmado; por padrão, essa ferramenta também aciona reset por RTS ao iniciar. Portanto, o boot legível abaixo ocorreu após o ciclo de alimentação e esse reset adicional do monitor — o log não é apresentado como captura isolada do primeiro instante de energização. O firmware informou `NVS queue restored: count=3 next_sequence=4`. O `LIST` após esse boot confirmou `count=3` e os três IDs `(1,1)`, `(1,2)` e `(1,3)`, destino 2, `PENDING`, `content_len=14`.

Não houve comando `ADD` depois do ciclo de alimentação, portanto a sequência 4 foi observada como próximo valor restaurado, sem criar uma quarta mensagem.

## Evidências

- [Transcrição serial de criação, reset e continuidade](bench-runs/2026-11-18/2b2o/monitor-node-a-reset-sequence.txt)
- [Transcrição após ciclo de alimentação, reabertura do monitor e LIST recuperado](bench-runs/2026-11-18/2b2o/monitor-node-a-post-power-cycle.txt)
- [Resultado da gravação app-only](bench-runs/2026-11-18/2b2o/flash-node-a-app-only-redacted.log) — cópia de publicação com o endereço MAC do dispositivo removido; o log local original foi preservado sem alteração.

As capturas seriais originais `monitor-node-a.log` e `monitor-node-a-post-power-cycle.log` permanecem inalteradas no checkout local. As transcrições versionadas removem somente sequências ANSI e bytes de controle da captura, além do trecho de ruído de abertura/erro de desconexão da primeira captura; as linhas relevantes do firmware foram mantidas. O log original de flash, que contém um identificador do dispositivo, também permanece local sem alteração.

## Conclusão e limites

- Recuperação após reset normal: **PASS**.
- Continuidade dos identificadores: **PASS** (`(1,3)` criado após restaurar `next_sequence=3`; após o ciclo, restaurado `next_sequence=4`).
- Recuperação após ciclo normal de alimentação: **PASS**, com três mensagens listadas após o boot.
- Transmissão RF: **não realizada**. Não foram usados `SEND`, `ARM` ou `PING`.
- Persistência no destinatário, corte de energia durante `nvs_commit`, brownout, endurance da flash e conteúdo após corrupção física: **não testados**.

O resultado valida a recuperação do snapshot local NVS nesta placa e nesta sequência controlada. Não constitui validação de tolerância a falhas durante uma escrita nem garantia de durabilidade remota.
