# Etapa 2B.2P — inbox persistente e confirmação durável

**Estado:** implementação e validação em software concluídas; validação física pendente.
**Hardware de bancada:** NODE_A/WROOM-32D/ID 1 e NODE_B/DevKit V1/ID 2.
**SDK:** ESP-IDF v5.5.6, target `esp32`, flash de 4 MB.

## Objetivo e semântica

Esta etapa faz o NODE_B persistir uma DATA válida antes de confirmar armazenamento. O fluxo é manual: NODE_B recebe `ARM`, NODE_A recebe `SEND <sequence>`, NODE_B valida peer, destino, sequência, frame e CRC, grava seu snapshot NVS, espera `nvs_commit` retornar sucesso e só então tenta transmitir uma confirmação durável. Há uma DATA e no máximo um ACK por sessão, sem retry automático.

`ACK` (tipo `0x04`) continua significando validação em RAM, como nas etapas anteriores. A etapa acrescenta `ACK_DURABLE` (tipo `0x05`), com o mesmo payload de dois bytes que identifica a origem da DATA e a sequência do cabeçalho. A distinção é explícita no tipo do frame; o ACK antigo não muda de significado. `ACK_DURABLE` afirma somente que o NODE_B confirmou o commit de sua inbox NVS. Não afirma entrega a gateway, TV Box ou servidor.

O NODE_A marca a mensagem como `ACKED_DURABLE` em seu snapshot local e conserva a cópia até `DROP` explícito. NODE_B armazena a mensagem como `STORED_DURABLE`. Nenhum dos lados remove mensagens automaticamente.

## Armazenamento e compatibilidade

- O componente `dtn_queue` é compartilhado. A fila local de saída continua no namespace NVS `ltv_queue`, chave `snapshot`.
- A inbox do NODE_B usa namespace e chave separados: `ltv_inbox` / `snapshot`. O perfil NODE_A não abre a inbox.
- Cada estrutura permanece limitada à capacidade configurada (quatro mensagens na bancada) e ao payload máximo já aceito pelo codec DATA.
- O snapshot agora é versão 2, com o mesmo layout binário versionado e CRC explícito da versão 1. O decoder continua aceitando v1, e uma alteração persistida grava a representação v2.
- A leitura de snapshot inválido, incompatível ou com CRC incorreto falha de forma fechada. O firmware não apaga NVS automaticamente e não habilita o serviço de rádio se a recuperação da inbox do NODE_B falhar.
- A origem da mensagem recebida permanece `(origin_id, sequence)`; o destino deve ser o NODE_B. Identificador repetido com destino e conteúdo idênticos é uma duplicata durável e não cria nova entrada nem nova gravação. Mesmo ID com conteúdo diferente é conflito e não recebe ACK positivo.
- A confirmação da NVS só é retornada após `nvs_set_blob` e `nvs_commit` terem sucesso. Em falha, a fila RAM não adota a mutação, a persistência congela novas alterações até nova recuperação e a sessão não envia `ACK_DURABLE`.
- Um timeout de armazenamento termina a sessão sem ACK, mesmo se uma operação tardia terminar depois do prazo. A mensagem pode já ter sido gravada; uma sessão manual posterior fará deduplicação antes de confirmar novamente.

`IN_FLIGHT` recuperado na fila de saída torna-se `FAILED`, sem reenvio automático. Uma tentativa interrompida não será reconstruída como autorização de transmissão. Na inbox, os itens `STORED_DURABLE` são preservados em reinicializações.

## Interface UART experimental

NODE_A mantém `ADD`, `LIST`, `STATUS <sequence>`, `SEND <sequence>`, `DROP <sequence>`, `ABORT`. NODE_B oferece esses comandos locais e `INBOX` para listar sua inbox persistente. `ARM` é aceito somente no NODE_B depois de recuperar sua inbox NVS com sucesso. `INBOX` informa quantidade, `(origin_id, sequence)`, origem, destino, estado, comprimento e conteúdo ASCII sanitizado.

O payload `ADD` permanece amostra experimental fixa. Não há sensores, descoberta, encaminhamento, criptografia, roteamento ou integração com datalogger. Os perfis padrão continuam com TX bloqueado; o perfil de fila experimental exige configuração opt-in e comandos manuais. Boot e recuperação NVS nunca iniciam TX.

## Procedimento físico futuro — sem execução nesta validação

Requer autorização específica para gravação e transmissão RF. Não usar `erase_flash` e não modificar eFuses.

1. Compilar/gravar os perfis `sdkconfig.bench-node-a-dtn-queue.defaults` e `sdkconfig.bench-node-b-dtn-queue.defaults` nos dispositivos físicos identificados por `/dev/serial/by-path/`, cada qual com build e `sdkconfig` independentes.
2. Reiniciar ambos e confirmar que o serviço informa recuperação local e entra em RX contínuo sem transmissão espontânea.
3. No NODE_B, enviar `INBOX`; depois `ARM`.
4. No NODE_A, executar `LIST`, selecionar uma mensagem `PENDING` e emitir `SEND <sequence>` explicitamente.
5. Confirmar nos logs: DATA/CRC/peer/ID válidos, armazenamento NVS confirmado no NODE_B, um `ACK_DURABLE` após o commit e `ACKED_DURABLE` no NODE_A. Verificar que a cópia de origem permanece na fila.
6. Reiniciar somente o NODE_B após encerramento normal. Executar `INBOX` e confirmar que a mensagem continua presente com o mesmo conteúdo e ID. Esse reinício verifica persistência local do destinatário; não altera a semântica do ACK no emissor.

Este procedimento ainda não foi executado. Os testes host usam armazenamento determinístico em memória, e os builds/auditorias não constituem validação física de NVS, rádio ou enlace.
