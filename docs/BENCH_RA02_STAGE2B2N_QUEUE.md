# Etapa 2B.2N — fila local volátil para mensagens DATA

## Escopo e estado

A Etapa 2B.2N acrescenta uma fila local de mensagens em RAM à bancada RA-02. O firmware permite adicionar mensagens de demonstração, listar e consultar estados, selecionar uma mensagem por sequência e iniciar manualmente uma única sessão DATA/ACK. A fila é independente de SX1278 e usa o codec DATA/ACK já validado.

Esta entrega é validada em software. Não houve gravação de firmware, uso de placas ou transmissão RF durante esta execução. O ensaio físico da fila permanece pendente.

## Componente e identificadores

O componente dtn_queue usa armazenamento estático, sem alocação dinâmica. A capacidade de cada instância é configurável entre 1 e 4 itens; os perfis experimentais fornecem capacidade 4. O conteúdo máximo é limitado aos 30 bytes do payload DATA existente, sem mudança do formato interoperável.

Cada mensagem recebe identificador (origin_id, sequence). Nesta versão, a origem é o ID lógico local e sequence cresce a cada inserção aceita. O contexto de unicidade é a vida da fila em RAM: a contagem reinicia depois de reset ou perda de alimentação. Não é identidade persistente para uso DTN. Se a sequência u32 se esgotar, a fila recusa novas inserções em vez de reutilizar valores.

Quando cheia, ADD retorna erro sem remover conteúdo ou consumir sequência. Uma mensagem só pode ser removida explicitamente em estado terminal por DROP.

## Estados

| Estado | Significado nesta etapa |
|---|---|
| PENDING | Inserida na fila e ainda sem tentativa |
| IN_FLIGHT | Selecionada por SEND e aguardando resultado DATA/ACK |
| ACKED_VOLATILE | O peer aceitou e validou DATA em RAM e o ACK correlacionado foi recebido; a cópia local permanece |
| FAILED | A tentativa terminou sem ACK válido, por erro, timeout ou aborto; o conteúdo permanece |

O fluxo válido é PENDING → IN_FLIGHT → ACKED_VOLATILE ou FAILED. Não existe retry automático, transição de volta para PENDING ou remoção automática. O ACK da 2B.2M/2B.2N não prova persistência no peer.

## Comandos UART0 no perfil experimental

| Comando | Efeito |
|---|---|
| ADD | Adiciona o conteúdo fixo LTV2B2N:QUEUED para o peer da bancada |
| LIST | Lista identificador, destino, estado e tamanho de cada item |
| STATUS seq | Consulta uma mensagem local pela sequência |
| SEND seq | NODE_A seleciona um item PENDING e faz uma tentativa DATA |
| ARM | NODE_B autoriza receber uma DATA e enviar no máximo um ACK |
| ABORT | Encerra a sessão ativa; mensagem em voo vira FAILED |
| DROP seq | Remove explicitamente uma mensagem FAILED ou ACKED_VOLATILE |

START e PING continuam sendo comandos dos perfis anteriores e não iniciam transmissões nesta imagem. UART continua usando o parser existente; linhas desconhecidas, parâmetros fora de faixa e linhas longas são rejeitados.

Cada ACK validado precisa corresponder ao peer, à sessão e ao ID da mensagem IN_FLIGHT. Um ACK ausente ou inválido deixa a mensagem retida. O receptor confirma apenas validação em RAM; não há fila de mensagens recebidas nesta entrega.

## Builds isolados

Use ESP-IDF v5.5.6, target esp32, flash de 4 MB e um build/sdkconfig por nó:

    export IDF_PATH="$HOME/.espressif/v5.5.6/esp-idf"
    export IDF_TOOLS_PATH="$HOME/.espressif/lora-v5.5.6"
    source "$IDF_PATH/export.sh"
    idf.py --version
    idf.py -B build/2b2n-node-a-queue -D "SDKCONFIG=$PWD/build/2b2n-node-a-queue/sdkconfig" -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-a-dtn-queue.defaults" build
    idf.py -B build/2b2n-node-b-queue -D "SDKCONFIG=$PWD/build/2b2n-node-b-queue/sdkconfig" -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-b-dtn-queue.defaults" build

Perfis:

- sdkconfig.bench-node-a-dtn-queue.defaults: NODE_A, ID 1.
- sdkconfig.bench-node-b-dtn-queue.defaults: NODE_B, ID 2.

Esses perfis opt-in não substituem os perfis normais, que continuam TX-lock. Não gravar as imagens sem autorização própria para o teste físico.

## Demonstração física futura

Depois de autorizada a gravação e o ensaio RF, abrir os monitores de NODE_A e NODE_B. A imagem não transmite no boot. Em NODE_B, enviar:

    ARM

Em NODE_A, criar itens distintos e conferir a fila:

    ADD
    ADD
    LIST

As sequências iniciais esperadas após boot limpo são 1 e 2. Com B armado, selecionar explicitamente o segundo item:

    SEND 2

O resultado esperado em A é ACK válido associado a (origin_id=1, sequence=2), com estado ACKED_VOLATILE e item ainda listado na fila. O item 1 permanece PENDING. Em B, a recepção DATA válida deve indicar peer 1, sequência 2, conteúdo e CRC OK; depois, um ACK físico pode ser tentado somente devido ao ARM manual. TxDone sem ACK válido em A não prova entrega.

Consultar o resultado:

    STATUS 2
    LIST

Este roteiro não foi executado nesta entrega. Não afirma persistência, entrega após reinicialização, confiabilidade DTN ou comportamento de armazenamento.

## Validação de software

Os resultados efetivamente executados nesta revisão estão em BENCH_RA02_STAGE2B2N_SOFTWARE_VALIDATION.md. Testes host e ASan/UBSan exercitam a fila, o codec e a FSM DATA/ACK sem periféricos, SPI ou RF.
