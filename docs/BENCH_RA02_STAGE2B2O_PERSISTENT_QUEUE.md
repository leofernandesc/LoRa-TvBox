# Etapa 2B.2O — persistência local da fila

## Escopo e estado

A fila local limitada continua usando o componente `dtn_queue`. Esta etapa acrescenta snapshots NVS versionados, restauração após reinicialização e commits antes de informar sucesso para `ADD`, transições de estado e `DROP`.

**Estado atual: PASS em software/build e validação física de recuperação do NODE_A após reset normal e ciclo normal de alimentação.** O relatório e os logs do ensaio estão em [BENCH_RA02_STAGE2B2O_PHYSICAL_VALIDATION_2026-11-18.md](BENCH_RA02_STAGE2B2O_PHYSICAL_VALIDATION_2026-11-18.md). Nenhuma transmissão RF foi realizada. Cortes durante `nvs_commit`, brownout, endurance e persistência no destinatário não foram validados.

O escopo continua limitado a quatro mensagens por nó, com o tamanho de conteúdo aceito pelo codec DATA. Não foram acrescentados DTN completo, encaminhamento, persistência no peer, retries ou remoção automática.

## Separação de responsabilidades

- `components/dtn_queue`: fila fixa em RAM e regras de estado, sem dependência de ESP-IDF ou flash.
- `components/dtn_queue_persistence`: serialização explícita, interface backend `load/save` e operações transacionais da fila. Uma mutação só altera a fila RAM depois de o backend confirmar `save`.
- `components/dtn_queue_nvs`: backend ESP-IDF 5.5.6 usando `nvs_flash_init`, `nvs_open`, `nvs_get_blob`, `nvs_set_blob` e `nvs_commit`.
- `main/manual_dtn_queue.c`: mantém os comandos UART existentes e solicita as mutações persistentes. `IN_FLIGHT` é gravado antes de qualquer tentativa física DATA.

O backend usa o partition padrão `nvs`, namespace `ltv_queue`, chave `snapshot`. A tabela de partições compilada manteve NVS em 24 KiB, partição `factory` em 1 MiB e flash de 4 MiB. O firmware **não** chama `nvs_flash_erase`; falhas de inicialização, leitura, validação ou escrita interrompem a operação de fila e preservam os bytes disponíveis para diagnóstico.

## Formato do snapshot v1

O blob é serializado campo a campo; não contém uma cópia de struct C. Inteiros são little-endian.

| Campo | Tamanho | Conteúdo |
|---|---:|---|
| Magic | 4 | ASCII `LTVQ` |
| Versão | 1 | `1` |
| Capacidade | 1 | capacidade configurada da fila |
| Contagem | 1 | quantidade de entradas |
| Flags | 1 | bit 0 indica sequência esgotada; bits restantes reservados e devem ser zero |
| Origem local | 2 | node ID dono do snapshot |
| Próxima sequência | 4 | próxima sequência monotônica; mantida mesmo após `DROP` |
| Entradas | variável | origin 2, sequence 4, destination 2, state 1, content length 1, conteúdo |
| CRC | 4 | CRC-32/IEEE little-endian dos bytes anteriores |

Com capacidade 4 e conteúdo máximo atual de 30 bytes, o snapshot máximo é 178 bytes. Decodificação verifica magic, versão, tamanho exato, CRC, capacidade, identidade do nó, sequência, origem/destino, estado, limites de conteúdo e IDs repetidos. Snapshot inválido ou de versão desconhecida bloqueia o serviço; não é substituído por uma fila vazia.

## Estados e recuperação

- `PENDING`, `FAILED` e `ACKED_VOLATILE` são restaurados com conteúdo e IDs.
- `IN_FLIGHT` indica uma tentativa interrompida. Na inicialização é convertido para `FAILED` e essa recuperação precisa ser confirmada no NVS antes de o serviço aceitar comandos. Não há retransmissão após reset.
- Snapshot ausente significa primeira utilização: inicia uma fila vazia e só grava o primeiro snapshot na primeira mutação. Não apaga nem sobrescreve chave existente.
- Erro ao gravar conserva a fila RAM anterior. Como o backend pode ter resultado ambíguo após uma falha de flash, a persistência deixa de aceitar novas mutações até ser reaberta no próximo boot. Consultas continuam disponíveis; `SEND` não começa sem a transição `IN_FLIGHT` confirmada.
- Se `ADD` retornar erro de persistência, não repita imediatamente: após reinicialização, `LIST` pode mostrar o item caso a NVS tenha completado uma atualização ambígua. O ID não é reportado como confirmado no retorno de erro.
- `DROP` continua sendo explícito, permitido apenas para mensagens terminais e só remove da RAM após o commit do novo snapshot.

`ACKED_VOLATILE` continua significando que o peer validou DATA somente em RAM. Persistir esse estado no emissor conserva a informação de que o ACK foi recebido; **não** transforma o ACK em prova de armazenamento durável no NODE_B. A mensagem permanece na fila até `DROP` explícito.

## Comandos preservados

`ADD`, `LIST`, `STATUS <seq>`, `SEND <seq>`, `DROP <seq>`, `ARM` e `ABORT` mantêm o parser e a forma de uso existentes. Nenhum comando é executado automaticamente no boot. `ADD` continua produzindo `LTV2B2N:QUEUED`; o destino continua sendo o peer configurado da bancada.

As mensagens `ADD ... persisted=NVS`, `state=IN_FLIGHT persisted=NVS`, ACKED/FAILED e `DROP ... snapshot committed` só são emitidas após o retorno bem-sucedido do `nvs_commit` do snapshot correspondente. Um erro é reportado como falha e não como persistência.

## Builds separados

Com ESP-IDF **v5.5.6**, target `esp32`, flash 4 MB:

```bash
export IDF_PATH="$HOME/.espressif/v5.5.6/esp-idf"
export IDF_TOOLS_PATH="$HOME/.espressif/lora-v5.5.6"
source "$IDF_PATH/export.sh"
idf.py --version

idf.py -B build/2b2o-node-a-persist \
  -D "SDKCONFIG=$PWD/build/2b2o-node-a-persist/sdkconfig" \
  -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-a-dtn-queue.defaults" build

idf.py -B build/2b2o-node-b-persist \
  -D "SDKCONFIG=$PWD/build/2b2o-node-b-persist/sdkconfig" \
  -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-b-dtn-queue.defaults" build
```

Os perfis persistentes continuam sendo opt-in de bancada. Os firmwares padrão continuam TX-lock. Consulte [validação de software](BENCH_RA02_STAGE2B2O_SOFTWARE_VALIDATION.md) e logs em `docs/bench-runs/2026-11-18/2b2o/`.

## Procedimento físico de recuperação sem RF

Este teste não requer NODE_B e não envia LoRa. O procedimento foi executado no NODE_A em 18/11/2026; consulte o relatório físico antes de repeti-lo. Confirmar a porta NODE_A em `/dev/serial/by-path/`; usar o symlink identificado, nunca presumir `/dev/ttyUSBx`.

```bash
# Build (comando acima) e depois, após confirmar o symlink físico:
idf.py -B build/2b2o-node-a-persist \
  -p /dev/serial/by-path/<symlink-confirmado-do-WROOM> flash
idf.py -B build/2b2o-node-a-persist \
  -p /dev/serial/by-path/<symlink-confirmado-do-WROOM> monitor
```

No monitor serial:

1. Enviar `ADD` duas vezes.
2. Enviar `LIST` e anotar `(1,1)` e `(1,2)` como `PENDING`.
3. Pressionar EN/RESET no WROOM e aguardar o boot.
4. Confirmar `NVS queue restored: count=2 next_sequence=3`.
5. Enviar `LIST`, `STATUS 1` e `STATUS 2`; conferir conteúdo, IDs e estados recuperados.

Não digitar `SEND`, `ARM`, `PING` ou outro comando de transmissão. O ensaio confirma recuperação após reset normal, não corte de alimentação durante uma escrita. Nenhuma alegação de preservação em falha no meio da gravação é feita por este teste.

## Referências de API

- [NVS API — ESP-IDF v5.5.6, ESP32](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/storage/nvs_flash.html)
- [Cabeçalho nvs.h — tag v5.5.6](https://github.com/espressif/esp-idf/blob/v5.5.6/components/nvs_flash/include/nvs.h)
- [Cabeçalho nvs_flash.h — tag v5.5.6](https://github.com/espressif/esp-idf/blob/v5.5.6/components/nvs_flash/include/nvs_flash.h)
