# Protocolo de comunicação LoRa/DTN — especificação conceitual v1.0

> **Não é um formato binário pronto para codificação.** Consolida as escolhas de planejamento da [Proposta Arquitetural v1.0](PROPOSTA_ARQUITETURAL_V1.md), sujeitas à revisão do orientador.

## 1. Modelo de comunicação

- **LoRa P2P raw**, não LoRaWAN. Heltec V4 com rádio SX1262 opera em **half-duplex**; transmitir e receber ocorrem em instantes diferentes.
- **Um encontro/sessão ativa por rádio**, com turnos alternados em pequenos lotes entre barcos.
- **Sem inventário inicial obrigatório** entre embarcações. Envio direto por prioridade temporal, um registro ambiental por pacote de dados.
- **Duas políticas distintas:** barco↔barco **best-effort** (sem retransmissões imediatas obrigatórias) e barco→gateway **upload confirmado** (com retomada de pendentes).
- **Registro recebido por barco ≠ entregue ao destino final**. ACK de outro barco, caso utilizado por controle de sessão, **nunca autoriza apagar o registro de origem**.

## 2. Descoberta de vizinhos

O beacon lógico `HELLO` anuncia versão de protocolo, tipo `BOAT` ou `GATEWAY`, ID e informações estritamente necessárias à descoberta. O conteúdo de beacon anterior ao handshake é **não confiável**.

| Emissor | Intervalo nominal para testes | Jitter preliminar |
|---|---:|---:|
| Barco | **10 s** | **±2 s** |
| Gateway fixo | **5 s** | **±1 s** |

Jitter/backoff devem reduzir colisões, mas não garantem descoberta. O rádio precisa estar em RX para escutar beacons; ocupado em TX não os recebe. Configuração deve ser reavaliada com SF/BW, ToA, ocupação do canal, autonomia e requisitos legais.

Ao detectar vizinho compatível, tentar abrir sessão **imediatamente**, sem aguardar inventário de vizinhos. Resolver negociações simultâneas com desempate por ID e backoff. Durante sessão barco–barco, prever **janelas periódicas coordenadas de escuta** para gateway. Detecção de gateway autenticado tem prioridade; trocar de sessão apenas em ponto seguro.

## 3. Handshake e autenticação

1. Identificar IDs e papéis declarados dos nós.
2. Autenticar **conhecimento de PSK comum à rede**, sem transmiti-la.
3. Usar nonces frescos e identificador de sessão para derivar uma **chave temporária de integridade/autenticação** das mensagens da sessão.
4. Vincular MAC de integridade à identidade alegada do emissor, destinatário, ID de sessão e número/nonce de mensagem, prevenindo replay no escopo definido.

**Segurança assumida:** a PSK autentica **pertencimento ao grupo**, não identidade única independente. Um nó com PSK pode se passar por outro ID. Não haverá **criptografia do conteúdo ambiental** nem assinatura digital fim a fim dos registros. Detalhes de algoritmo, formato de MAC, comprimento de tag, derivação e ciclo de chaves **em aberto**.

## 4. Identificação dos registros

- `node_id`: identidade única e persistente da embarcação.
- `record_id = (origin_node_id, persistent_sequence)`: identifica **cada medição** e continua igual em todos os saltos. Contador não pode ser reutilizado após reinício.
- `sender_node_id`: dispositivo que está transmitindo este **frame**, não necessariamente a origem do registro.
- `captured_at_utc`: instante de aquisição quando GPS fornece tempo válido; metadado informa se veio de GPS, estimativa de relógio local sincronizado ou valor desconhecido.
- Conteúdo ambiental previsto: temperatura, CO, CO₂, latitude/longitude, indicadores de validade e unidades. Esquema e codificação exatos não estão aprovados.

Datas de diferentes origens são ordenadas por recência quando confiáveis; fallback para dados sem horário válido será especificado depois. Não confundir relógio sem sincronização com relógio GPS.

## 5. Sessão barco–barco (baseline aprovado)

1. Cada lado solicita ao **datalogger** um snapshot lógico dos registros disponíveis no começo da sessão, incluindo registros de terceiros, ordenados por recência.
2. Novos registros coletados durante a sessão **não entram** nesse snapshot.
3. O transmissor envia **um registro por pacote LoRa**, em pequenos lotes consecutivos; depois passa a vez ao outro barco. Tamanho do lote e controle de fluxo serão medidos, não fixados agora.
4. O receptor faz validação mínima da integridade de frame/mensagem, coloca o pacote em **buffer limitado** e encaminha ao armazenamento de longo prazo. **Deduplicação posterior ou concorrente em segundo plano**, identificando registros pelo `record_id`, não impede os próximos recebimentos.
5. Dados duplicados podem ocupar rádio/buffer temporariamente; o processo deve ter política explícita para indisponibilidade/lotação do datalogger. Não declarar persistência apenas porque o pacote entrou em RAM.
6. **Sem retransmissão imediata obrigatória** de registros não recebidos. O barco emissor mantém todos os seus registros até receber ACK válido de gateway.
7. Finalizada a sessão, não persistir cursor por vizinho. No próximo encontro, recomeçar pelos registros recentes. Aplicar **cooldown após encontros concluídos** com o mesmo ID, exceto gateways; duração a definir.
8. Se o contato cair, retornar à descoberta. A sincronização pode ser parcial; não prometer bases iguais nem entrega garantida entre barcos.

**Mecanismos futuros, não requisitos do baseline:** inventário incremental, pedidos de IDs faltantes, ARQ seletivo barco↔barco, otimização de histórico antigo ou conhecimento durável do estado de vizinhos. Podem ser comparados experimentalmente se a redundância for alta.

## 6. Sessão barco→gateway (política confiável)

O gateway terrestre anuncia seu papel e precisa concluir **autenticação de sessão** antes que qualquer ACK possa autorizar exclusão.

- O barco oferece **todo o acervo disponível**, inclusive registros de outras origens, do mais recente para o mais antigo.
- O gateway grava cada registro (ou confirma que já está gravado) **de modo durável e idempotente** e emite ACK autenticado relacionado ao(s) `record_id` exato(s).
- Somente registros cobertos por **ACK válido do gateway** podem ser removidos localmente. Dados pendentes, erro de armazenamento, sessão interrompida ou ACK perdido **não** autorizam exclusão.
- Se o barco retransmitir um registro já gravado, o gateway deve deduplicar e confirmar novamente; não assumir *exactly-once* no rádio.
- Encerramento por interrupção é **descarregamento parcial**, mesmo que registros já confirmados tenham sido apagados. Descarregamento integral significa confirmação de todos os registros definidos para a sessão.

**Duas confirmações separadas:**
1. ACK **LoRa** gateway→barco: dados persistidos localmente; pode autorizar exclusão no barco.
2. Confirmação **internet** servidor central→gateway: dados persistidos na base unificada; permite avançar fila persistente do gateway.

A sincronização via internet não bloqueia o encontro LoRa, mas o gateway **não pode confirmar** dados que não consegue preservar até sua entrega central. A aplicação de backend não integra esta etapa do firmware.

## 7. Mensagens lógicas possíveis (ainda não congeladas)

| Mensagem conceitual | Papel |
|---|---|
| HELLO | Beacon de descoberta com tipo e ID declarados |
| SESSION_OPEN / AUTH | Abertura e autenticação com nonces |
| DATA | Um registro ambiental com IDs de origem e transmissor |
| TURN / FLOW | Alternância de lotes, limites e controle de sessão |
| GATEWAY_ACK | Confirmação autenticada da persistência do(s) registro(s) no gateway |
| SESSION_CLOSE / ERROR | Encerramento ou falha |

Nomes, tamanho, bytes e formato de controle **não são aprovados**; poderá haver fusão entre mensagens. ACKs de gateway podem confirmar IDs individuais ou conjuntos exatos, a escolher. Não criar automaticamente INV_PAGE/WANT/ARQ como requisito do baseline.

## 8. Pontos de especificação posterior

- Tipo/tamanho de campo, versão, serialização independente de memória C, CRC de rádio e MAC de aplicação.
- Se um registro completo cabe no payload permitido após cabeçalhos e tag MAC; se não, rever codificação ou definir fragmentação.
- SF, BW, CR, canal, potência, antena, ToA e conformidade RF; intervalo de TX/RX e janela de descoberta.
- Tempo de handshake, tamanho/tempo dos turnos, cooldown, timeout, comportamento de três barcos audíveis.
- Persistência de sequência, concorrência RX→datalogger, limite/falha de buffer, recuperação após falha, tombstone de registros já entregues.
- Estratégia de provisionamento e renovação da PSK, mitigação de falsificação de ID dentro do grupo.

Ver [VALIDATION.md](VALIDATION.md) para testes que devem anteceder qualquer afirmação de desempenho.

## Apêndice de bancada — confirmações experimentais 2B.2M/P

Este apêndice registra uma extensão **experimental da bancada RA-02/SX1278**, não altera nem congela o protocolo conceitual DTN acima. No codec local do protótipo, `ACK` tipo `0x04` continua significando que o peer validou DATA em RAM. O tipo adicional `ACK_DURABLE` (`0x05`) tem o mesmo payload correlacionador (origem da DATA) e ecoa a sequência do cabeçalho, mas só é emitido depois de o NODE_B confirmar `nvs_commit` da inbox `ltv_inbox`. A diferença de tipo impede reinterpretar silenciosamente ACKs antigos.

O NODE_A registra esse resultado como `ACKED_DURABLE`, sem apagar a cópia local; NODE_B persiste a entrada como `STORED_DURABLE` e deduplica por `(origin_id, sequence)`. `ACK_DURABLE` não é autenticado nesta etapa, não comprova entrega a gateway/TV Box/servidor e não é ainda o ACK autenticado de gateway definido na seção 6. O formato experimental e seu comportamento são descritos em [2B.2P](BENCH_RA02_STAGE2B2P_PERSISTENT_RECEIVER_INBOX.md); sua validação física está pendente.
