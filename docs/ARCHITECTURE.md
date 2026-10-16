# Arquitetura do subsistema LoRa/DTN — proposta v0.1

**Situação:** documento de discussão, não especificação congelada.  
**Responsabilidade nesta fase:** ESP32 + rádio LoRa + protocolo de comunicação. A TV-Box é apenas um serviço externo de armazenamento abstrato; integração e formato serial não são definidos aqui.

## 1. Requisitos extraídos das orientações do professor

R1. Uma embarcação em deslocamento coleta continuamente registros de GPS e parâmetros ambientais: CO, CO₂ e temperatura.

R2. Em períodos sem encontro, conserva os dados localmente.

R3. O rádio permanece apto a descobrir embarcações próximas e emite anúncios periódicos.

R4. Ao detectar outra embarcação, inicia intercâmbio **bidirecional**: cada nó precisa obter os registros que ainda não tem, priorizando os mais recentes.

R5. O enlace pode desaparecer em qualquer instante: encontros de duração **imprevisível** ocorrem com barcos em sentidos opostos, no mesmo sentido ou cruzando trajetórias. Progresso parcial é resultado válido; não há tempo mínimo garantido.

R6. O processo pode se repetir em novos encontros, inclusive com participantes diferentes.

R7. O gateway **permanece em terra firme**, em porto, vila ou ponto estratégico, **tem conexão à internet e pode compartilhar dados com gateways distantes**. Deve receber **todo o acervo disponível** no barco, inclusive medições originalmente coletadas em outras embarcações. O descarregamento é completo como objetivo de transferência, com progressão/retomada quando o contato for interrompido. Cada registro deve preservar o identificador da embarcação de origem.

### Interpretação técnica proposta

Modelar embarcações como nós DTN equivalentes, que fazem **replicação oportunista por encontros**, em vez de roteamento multi-hop com próximo salto conhecido. Não assumir conectividade fim a fim.

A frase “até que todas as informações em ambos sejam iguais” define **objetivo de convergência para a união dos registros** enquanto o encontro dura. Não é uma garantia de conclusão: tempo de contato, colisões, capacidade RF e volume de dados podem tornar a igualdade impossível em um único encontro.

## 2. Limites do sistema

**Incluído:** descoberta via LoRa; negociação de sessão; troca de resumos/inventário; identificação de diferenças; solicitação e transferência de registros; ACK de recepção persistida; interrupção/retentativa; transferência para gateway; métricas de comunicação; testes em bancada e campo.

**Excluído nesta fase:** drivers de CO/CO₂/GPS/temperatura, calibração de sensores, persistência SQLite, software da TV-Box, protocolo serial entre ESP32 e TV-Box, conectividade do gateway à internet, aplicações web.

Interfaces abstratas para entrada e armazenamento dos registros são necessárias **apenas como contratos**, sem implementar a TV-Box.

## 3. Topologia lógica

Embarcação A ↔ Embarcação B ↔ Embarcação C (encontros independentes e não simultâneos).  
Embarcação ↔ Gateway **fixo em terra firme** (porto, vila ou localidade ribeirinha; contato de descarregamento).
Gateway ↔ **infraestrutura de internet** ↔ outros gateways (conectividade confirmada). Topologia de compartilhamento **proposta**: gateways → serviço/base central, com sincronização persistente e deduplicada.

Cada embarcação é apta a transmitir **e** receber. Gateway é outro perfil de execução, com funções de descoberta, recepção e confirmação de dados; não há necessidade de classe permanente “intermediário” ou “transmissor”.

**Distinção:** retransmitir um registro que veio de outra embarcação é comportamento normal. O identificador de origem **não muda** durante a replicação; o identificador do transmissor do frame representa apenas o salto atual. Identidades e registros de embarcações distintas não podem se misturar no armazenamento.

### 3.1 Camada de conectividade entre gateways (fora do firmware LoRa nesta fase)

**Requisito confirmado:** os gateways terrestres possuem internet e podem compartilhar informações independentemente da separação geográfica.

**Proposta recomendada:** gateway recebe o registro via LoRa → faz commit em armazenamento local persistente → emite ACK local ao barco → sincroniza assincronamente via internet para um servidor/base central → serviço central deduplica por `record_id` e associa a origem da embarcação (não confundir com o barco que fez a entrega ou o gateway). Uma conexão momentaneamente indisponível não deve invalidar os recibos de registros já persistidos pelo gateway. Garantir cópia durável até a confirmação central.

**A decidir:** centralização única versus múltiplas bases replicadas; política de backup/falha de gateway; domínio global de coleta; protocolo de subida pela internet. Nenhum serviço cloud será implementado agora.

## 4. Componentes lógicos do firmware

| Componente | Responsabilidade | Não deve assumir |
|---|---|---|
| Radio HAL | Inicializar módulo, TX/RX, interrupções, RSSI/SNR, perfil RF | Chip ou pinagem já selecionados |
| Discovery | Anúncios periódicos, janelas de escuta, descoberta e prevenção básica de colisões | Encontro garantido |
| Session Manager | Abertura, arbitragem de iniciador, identidade do par, timeout, término e recuperação | Rádio full-duplex |
| Inventory / Sync | Resumir conjunto de registros, detectar diferenças, planejar transferências nos dois sentidos | Inventário cabe num pacote |
| Transfer | Pedidos, blocos, ACK, retry, continuidade entre contatos, ordenação | Pacote recebido equivale a persistido |
| Record Store (interface) | Enumerar IDs, consultar conteúdo, aceitar idempotentemente novos registros, confirmar gravação durável | TV-Box, SQLite ou flash concretos |
| Gateway Service | Receber lote de upload e enviar confirmações depois de persistir | Apagar dados do barco |
| Telemetry | Medir rádio ativo, sessões, registros úteis, erros, duplicatas e perdas | Telemetria obrigatoriamente via rede |

Uma implementação futura pode juntar componentes pequenos, mas as responsabilidades precisam continuar separadas para permitir testes.

## 5. Fluxo de comportamento proposto

### 5.1 Embarcação ociosa

1. Continua gerando/recebendo registros via interface (temporariamente mockada).
2. Escuta o canal de descoberta e transmite beacons curtos de tempos em tempos com jitter.
3. Ao ouvir um anúncio compatível, identifica o par e tenta estabelecer sessão.
4. Se nenhum par responder, retorna a RX/descoberta sem descartar registros.

A escolha entre RX contínua, janelas de RX e duty cycle dependerá de alimentação disponível. “Módulo receptor ligado” no conceito inicial não implica consumo zero nem escuta simultânea durante TX.

### 5.2 Encontro barco–barco

1. Anúncio e resposta; emparelhamento lógico por IDs, com desempate determinístico de quem coordena.
2. Alocação de sessão única entre os dois dispositivos, sem ambos iniciarem transmissões concorrentes.
3. Negociação **curta e incremental** de registros ausentes, iniciando pelos mais recentes. Evitar exigir a transmissão de um inventário completo antes do primeiro dado útil.
4. Transferência alternada, em uma direção por vez (LoRa half-duplex), tentando entregar registros recentes já nos primeiros ciclos.
5. Persistência/aceite pelo destino, emissão de ACK e avanço da sessão.
6. Repetição até atingir o inventário comum ou perder o enlace; qualquer limite local de tempo/volume é de controle de protocolo, **não uma estimativa garantida da duração do encontro**.
7. Finalização explícita quando possível; interrupções não invalidam cópias previamente confirmadas.

**Prioridade confirmada:** em cada sentido, enviar primeiro registros ausentes com maior data de aquisição, **sem favorecer a origem local em detrimento de registros mais recentes de terceiros**. A razão é a relevância temporal do monitoramento ambiental. Estratégias para impedir fome de histórico antigo ficam como trade-off futuro, e não podem silenciosamente substituir a ordem recente → antiga definida pelo projeto.

### 5.3 Encontro barco–gateway

1. Detectar **gateway estacionário instalado em terra**, identificar gateway e abrir sessão.
2. Consultar o que o gateway já possui, evitando reenvio desnecessário, com reconciliação incremental recente → antiga.
3. Transferir registros faltantes **do barco ao gateway**, incluindo dados próprios e recebidos de outros barcos, com confirmação vinculada a persistência e identidade de origem preservada.
4. Após ACK válido de persistência durável para cada `record_id` (ou lote explicitamente enumerado), marcar como entregue no gateway e autorizar a **remoção local somente dos registros confirmados**, com recuperação segura após reinício.
5. Finalizar ou retomar em encontro posterior; só informar **descarregamento completo** quando todos os registros contemplados estiverem confirmados no gateway. Os registros sem confirmação permanecem no barco.

**Diretriz de retenção preferida pelo responsável:** “descarregar todos os dados” significa transferir todo o acervo disponível ao gateway, com deduplicação e confirmação do armazenamento. **Após confirmação durável e verificável pelo gateway, o barco pode apagar os registros confirmados, sejam próprios ou de terceiros; registros pendentes não são apagados.** Esse ACK significa **recepção persistida no gateway** e não é automaticamente uma confirmação de ingestão na nuvem. O gateway precisa garantir encaminhamento confiável para a rede compartilhada (fila durável, retry e deduplicação). A implementação da internet e do armazenamento permanece fora do escopo da fase atual.

## 6. Máquina de estados sugerida

| Estado | Evento de entrada | Condição típica de saída |
|---|---|---|
| IDLE_DISCOVERY | Inicialização ou fim de sessão | anúncio recebido / janela para beacon |
| HANDSHAKE | Par compatível encontrado | par aceitou, conflito ou timeout |
| INVENTORY_SYNC | sessão estabelecida | diferenças calculadas |
| DATA_EXCHANGE | registros pendentes entre barcos | sincronizado, limite alcançado ou perda |
| GATEWAY_UPLOAD | sessão com gateway estabelecida | upload concluído, limite ou perda |
| SESSION_CLOSE | conclusão acordada | retorno à descoberta |
| RECOVERY | timeout, rádio reiniciado, erro persistência | recomeçar descoberta, manter registros |

Os estados são **abstrações de protocolo**, não tarefas FreeRTOS determinadas. Recomenda-se uma única autoridade de controle de TX/RX para não ocorrer corrida no transceptor.

## 7. Invariantes fundamentais

- Nenhum dado é descartado apenas porque outro barco enviou ACK.
- **Somente** um recibo válido do gateway, associado ao `record_id` (ou lote inequívoco), após commit durável, autoriza exclusão local do registro confirmado. ACK perdido, inválido ou referente a registro diferente **não** autoriza exclusão.
- Falha, reinício ou interrupção entre ACK e limpeza local deve ser recuperável sem apagar registros não confirmados. Deduplicação no gateway deve tornar inofensivo reenviar registros já aceitos.
- Um ACK só prova a aceitação especificada pelo protocolo; ACK de persistência só após commit durável do armazenamento.
- Identificador de registro é estável e globalmente desambiguado.
- Receber o mesmo registro múltiplas vezes não cria múltiplas cópias lógicas.
- Falhas no enlace nunca alteram a identidade ou o timestamp de origem do registro.
- Qualquer nó pode participar de encontros subsequentes sem depender do criador do registro.
- A ausência de gateway não impede a troca entre barcos.
- Estouro de capacidade, inconsistência de inventário e reinício não devem levar a perdas silenciosas.
- Informação recebida de terceiros permanece identificada como de terceiros.

## 8. Limitações e riscos

- **Capacidade do enlace:** a duração de contato não pode ser prevista a priori; o sistema precisa entregar registros úteis no começo do encontro. Em avaliação experimental podem ser registradas durações observadas e usados cenários de contato curtos, médios e longos, sem pressupor que esses valores representem todas as trajetórias reais.
- **Half-duplex:** TX impede ouvir simultaneamente; timeouts variam com SF/BW/payload.
- **Conflitos:** vários barcos poderão ser audíveis ao mesmo tempo. O MVP trata uma sessão por rádio; demais aguardam/backoff.
- **Inventário extenso:** não pressupor que a lista de IDs cabe em único pacote LoRa.
- **Mobilidade:** RSSI/SNR mudam rapidamente durante a aproximação e afastamento.
- **Persistência:** se a TV-Box falhar ou demorar, o protocolo não pode reconhecer como durável algo que ainda está só em memória.
- **Múltiplos gateways conectados:** a internet possibilita consolidação do acervo recebido por G1 e G2 sem que o barco entregue duas vezes. **Proposta, não fato confirmado:** uma base central comum, com `record_id` global e ingestão idempotente. Se um gateway estiver temporariamente offline, ele deve preservar o acervo já aceito e enviá-lo depois, sem depender de novo contato com o barco. Se não houver fila persistente e recuperação, ACK local não é suficiente para assegurar coleta no sistema central.
- **Reaquisição de registros antigos:** um barco que já descarregou um dado poderá reencontrar outra embarcação que ainda o armazena. Recibos/índices compactos de registros entregues, com política de expiração, podem evitar cópias e uplinks inúteis; o formato exato segue aberto.
- **Tempo real:** preferir timestamp da coleta (GPS quando válido) + contador monotônico e metadados de qualidade; relógios dos barcos podem divergir.
- **Conformidade RF e segurança:** banda, canal, antena, potência e autenticação dependem de decisões verificadas com hardware e legislação.

## 9. Restrições técnicas provisórias

ESP-IDF nativo, linguagem C ou C++ a definir; usar FreeRTOS, SPI e infraestrutura do ESP-IDF conforme necessário. Placa de referência informada: **Heltec LoRa V4**, assumida provisoriamente como **WiFi LoRa 32 V4 (ESP32-S3 + SX1262)** segundo fabricante; confirmar se é V4-R2 ou V4-R8, revisão V4.2/V4.3, região e pinagem antes do driver/flash. Isolar SX1262 em Radio HAL. Sem Arduino ou pinagem herdada do protótipo por padrão.

## 10. Critérios de aceitação da arquitetura

A proposta estará apta à implementação quando um encontro A–B representar corretamente diferenças nos dois sentidos, um encontro interrompido não causar perda de dados, um encontro seguinte continuar útil, e o gateway confirmar apenas dados efetivamente aceitos. Ver [VALIDATION.md](VALIDATION.md) e [DECISIONS.md](DECISIONS.md).
