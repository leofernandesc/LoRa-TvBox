# Revisão de engenharia e arquitetura — Etapa 2B.2O

**Data da revisão:** 18/11/2026

**Branch:** `feature/ra02-esp32-bench`
**Escopo:** implementação de persistência da fila e arquitetura de bancada em torno dela. A revisão não equivale a auditoria de segurança do produto completo, certificação RF ou validação física de NVS.

## Resultado executivo

A alteração mantém a fila pequena, transforma mutações em operações persistentes explícitas e mantém o rádio fora da camada de armazenamento. O fluxo grava `IN_FLIGHT` antes de chamar TX; uma tentativa interrompida é restaurada como `FAILED`, sem retransmissão automática. O backend não apaga NVS em caso de erro e o firmware padrão continua sem o serviço manual de fila.

Não encontrei defeito de software que impeça o próximo ensaio físico de **reset normal sem RF**. Suíte host e sanitizers passaram, os dois perfis experimentais e os dois firmwares padrão compilaram para ESP32/4 MB, e auditorias ELF confirmaram presença do backend somente nos perfis de fila. A retenção real em flash ainda depende de teste na placa.

## Arquitetura implementada e limites

```text
[UART/manual app] ─► [link_session + link_packet] ─► [manual_session_tx] ─► [ra02_radio / SX1278]
       │                                                                  │
       │                                                          RX FIFO/IRQ
       │                                                                  ▼
       │                                             [ra02_rx_frame + ra02_rx_adapter]
       │                                                                  │
       ├─ comandos ADD/LIST/STATUS/SEND/DROP/ARM/ABORT                     └──► eventos de sessão
       ▼
[dtn_queue: RAM fixa, 4 entradas]
       │ mutações em cópia candidata; atualiza RAM só após save confirmado
       ▼
[dtn_queue_persistence: regras + snapshot binário versionado + load/save]
       ▼
[dtn_queue_nvs: ESP-IDF NVS, namespace/key próprios]
```

- `dtn_queue` mantém identidade, conteúdo, destino, sequência e estado; continua independente de ESP-IDF.
- `dtn_queue_persistence` codifica os bytes do snapshot sem serializar uma `struct`, valida os limites e centraliza mutações confirmadas.
- `dtn_queue_nvs` fornece o backend concreto e chama `nvs_commit` antes de informar sucesso.
- `main/manual_dtn_queue.c` continua sendo uma aplicação experimental de bancada. UART, sessão, fila e chamadas do rádio estão juntos no serviço manual por escopo; isso não deve ser confundido com a arquitetura final de gateway/DTN.
- `link_packet` define o quadro/codificação e `link_session` controla o DATA/ACK e valida pares/sequências. `ra02_rx_frame` e `ra02_rx_adapter` fazem a ponte de FIFO/IRQ para os eventos usados pelo transporte. `link_transport/host_link` exercita parte desse caminho apenas em host.
- `ra02_radio` mantém SPI, registradores, FIFO e IRQ SX1278. O transporte e o codec têm dependência menor do chip, mas a independência do codec não significa que exista um backend SX1262 pronto ou interface de rádio unificada completa.
- O NVS de 2B.2O é uma persistência local experimental para a fila pequena da bancada. A arquitetura final descrita no README mantém a TV Box/SQLite como solução inicial para histórico e gateway; o snapshot NVS não substitui essa decisão nem é o contrato final do datalogger.

| Camada | Implementado nesta branch | Ainda não provado/implementado |
|---|---|---|
| Rádio | Driver RA-02/SX1278, SPI, RX FIFO/IRQ, TX experimental manual em perfil opt-in | Backend Heltec/SX1262, abstração de rádio completa comum, ensaios de alcance/EIRP |
| Quadro/sessão | Codec versionado de bancada, PING/PONG, DATA/ACK com IDs e controle manual | Handshake autenticado, anti-replay criptográfico, descoberta, beacons e multi-hop |
| Fila | Quatro mensagens locais, estados explícitos, seleção/envio manual | Encaminhamento automático, snapshots de encontro, deduplicação global e políticas DTN |
| Persistência | Snapshot local NVS do emissor com recuperação fail-closed | NVS física testada após reset, persistência no peer/gateway, confirmação durável remota |
| Aplicação/dados | Conteúdo fixo de demonstração e comandos UART | Sensores/GPS/UTC, serial para TV Box, Armbian/SQLite, sync central e gateway |

O resultado é uma bancada que já validou o caminho de enlace em sessões físicas anteriores e agora oferece persistência local testável em software. Não é ainda um nó DTN operacional: a fila não descobre vizinhos nem encaminha mensagens sozinha, e o RX do serviço manual não persiste DATA recebida no NODE_B.

A NVS foi implementada conforme a API do ESP-IDF v5.5.6: foram verificados os headers instalados em `components/nvs_flash/include/nvs.h` e `nvs_flash.h`, além da documentação Espressif consultada via MCP. O contrato local dos headers declara que mudanças devem ser confirmadas por `nvs_commit`; o backend executa essa chamada para cada snapshot. A inicialização não chama `nvs_flash_erase`.

## Pontos fortes confirmados

1. **Formato explícito e versionado:** magic `LTVQ`, versão, capacidade, contagem, flags de esgotamento da sequência, identidade, próximo ID, entradas little-endian e CRC-32/IEEE. Limites são verificados antes de copiar conteúdo.
2. **Mutação transacional em RAM:** operações trabalham numa fila candidata. Só depois do `save` bem-sucedido a cópia candidata substitui o estado RAM. `ADD` não retorna ID como persistido antes do commit; `DROP` mantém a mensagem se o commit falha.
3. **Ordem segura para TX:** `IN_FLIGHT` é persistido antes da chamada do driver. Se essa gravação falha, o código não chama TX.
4. **Sem envio de recuperação:** uma entrada `IN_FLIGHT` no snapshot de boot vira `FAILED` e a nova situação precisa ser gravada antes do serviço aceitar comandos.
5. **Sem exclusão implícita:** `ACKED_VOLATILE` é preservado e continua significando validação da DATA em RAM no peer. Só `DROP` explícito remove estados terminais.
6. **Falha fechada:** dados com CRC inválido, versão desconhecida, perfil incompatível ou erros de leitura não são substituídos por fila vazia. Erro de gravação congela as mutações até reabertura.
7. **Proteção de identidade monotônica:** a sequência continua mesmo após `DROP`; o novo teste também confirma que o estado de sequência esgotada sobrevive ao snapshot e não é reciclado.
8. **Isolamento experimental:** o ELF padrão NODE_A/NODE_B não contém `ltv_manual_dtn_queue_run` nem `ltv_dtn_queue_nvs_open`; os perfis de fila contêm os símbolos correspondentes. Nenhuma gravação foi realizada nesta revisão.

## Feedbacks e insights registrados

### R1 — Erro de commit pode ter resultado ambíguo

A documentação do ESP-IDF 5.5.6 descreve que determinadas falhas de atualização NVS podem deixar o novo valor escrito e a finalização pendente até nova inicialização. O backend trata todo retorno diferente de `ESP_OK` como não confirmado, mantém a fila RAM anterior e desabilita novas mutações até o próximo boot. Essa é a decisão conservadora correta e evita relatar falso sucesso.

Há uma consequência de produto: após `ADD` reportado como não confirmado, o snapshot novo pode aparecer no próximo boot se a NVS tiver completado a atualização. O usuário deve executar `LIST` antes de repetir `ADD`, pois uma nova tentativa pode criar outra mensagem experimental. Não se introduziu idempotência de comandos nesta entrega.

### R2 — `nvs_commit` ocorre no caminho do serviço RX

O serviço manual executa commits síncronos no loop que também processa comandos e consulta o rádio. Para a demonstração atual, com quatro itens e sessões manuais, a simplicidade é adequada. Antes de aumentar tráfego ou manter recepção contínua com SLA, medir a latência máxima de commit em placa e verificar se o intervalo sem polling permite perda/overflow da FIFO RX. Somente se a medição mostrar risco, mover persistência para uma task/fila de eventos; não adicionar concorrência agora sem necessidade.

### R3 — Vida útil e custo de escrita ainda não caracterizados

O snapshot inteiro é atualizado em `ADD`, `IN_FLIGHT`, `ACKED_VOLATILE`/`FAILED`, recuperação de tentativa e `DROP`. O tamanho é pequeno (até 178 bytes), mas não foram medidos latência, ciclos de erase, energia ou frequência de uso. Para uma versão operacional, estimar gravações diárias por nó e comparar com a endurance documentada da flash; manter a política atual enquanto uso for experimental e limitado.

### R4 — Snapshot preso ao ID local e à capacidade

Trocar `CONFIG_LTV_NODE_ID` ou reduzir capacidade faz a abertura recusar o snapshot, preservando os bytes. Isso evita atribuir mensagens ao nó errado ou truncar a fila, mas exige procedimento de migração manual se a configuração mudar. Não automatizar migração até existir requisito real e backup recuperável.

### R5 — CRC detecta corrupção, não adulteração

CRC-32 ajuda a identificar corrupção acidental e não autentica o snapshot. NVS Encryption não está configurada, e proteção contra leitura/modificação física da flash está fora do escopo. Não descrever o checksum como segurança criptográfica.

### R6 — ACK localmente persistido não é ACK durável do destino

O emissor pode preservar `ACKED_VOLATILE` em sua própria NVS, porém o receiver atual não grava DATA antes de responder. O significado do ACK continua limitado à validação em RAM no NODE_B. Uma futura remoção por confirmação de gateway requer outro contrato, autenticado e emitido após persistência durável no destino.

### R7 — Single-writer é pressuposto atual

A fila e o handle NVS são usados pelo serviço manual em uma única task, sem mutex ou API opaca. As mutações do firmware atual passam pelo repositório persistente. Se novos consumidores ou tasks forem introduzidos, a propriedade de single-writer deverá ser mantida por arquitetura ou protegida por sincronização; hoje não há motivo para adicionar locks especulativos.

### R8 — Dependência CMake ampla, mas código removido do ELF padrão

`dtn_queue_persistence` e `dtn_queue_nvs` estão em `PRIV_REQUIRES` permanente para o scanner de componentes do ESP-IDF propagar includes durante a configuração. A fonte da aplicação que usa persistência permanece condicionada ao perfil manual de fila e a auditoria ELF confirma ausência do backend no perfil normal. Isso é aceitável para a árvore atual; pode ser simplificado numa refatoração de build se o registro condicional de componentes for adotado sem reduzir a reprodutibilidade.

## Validações realizadas nesta revisão

- `./tools/test_host.sh`: 28 linhas/grupos `PASS`, incluindo reinício simulado, estados, `DROP`, falha de armazenamento, `IN_FLIGHT`, esgotamento de sequência e recusa de ID/capacidade incompatíveis.
- `SANITIZE=1 ./tools/test_host.sh`: mesmos 28 `PASS` com ASan/UBSan.
- Builds ESP-IDF v5.5.6, target `esp32`, flash 4 MB: NODE_A fila/NVS, NODE_B fila/NVS, NODE_A padrão e NODE_B padrão — 4/4 PASS.
- Auditoria ELF: 4/4 PASS. Perfis manuais de fila incluem NVS; perfis padrão têm TX manual e backend NVS ausentes.
- Nenhum teste foi apresentado como validação física da NVS. Nenhuma placa foi gravada e nenhum RF foi transmitido.

Detalhes e logs estão em [validação de software](BENCH_RA02_STAGE2B2O_SOFTWARE_VALIDATION.md) e `docs/bench-runs/2026-11-18/2b2o/`.

## Fechamento da 2B.2N

A execução física da 2B.2N foi **PASS funcional**. A ausência de readback final `RegOpMode=0x89` após `STATUS`/`LIST` permanece explicitamente registrada. O TX de cada pacote retornou a standby verificado e o serviço rearmou RX contínuo como estado ocioso. Standby terminal não é requisito enquanto o rádio não transmite; o serviço pode permanecer RX contínuo para novas sessões manuais.

## Próximo passo recomendado

Na data desta revisão, o próximo passo era validar a recuperação NVS em NODE_A sem RF. Esse ensaio foi concluído depois: três itens foram recuperados após reset normal e ciclo de alimentação, com `next_sequence=4`. Consulte [o relatório físico e os logs](BENCH_RA02_STAGE2B2O_PHYSICAL_VALIDATION_2026-11-18.md). Ainda não foram caracterizados corte de energia durante uma escrita, endurance ou brownout.

**Classificação atual:** 2B.2N física = PASS funcional; 2B.2O software/build = PASS; recuperação NVS física de NODE_A após reset e ciclo normal = PASS.
