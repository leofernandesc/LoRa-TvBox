# Arquitetura LoRa/DTN — versão de discussão v1.0

> Documento de apoio à [Proposta Arquitetural v1.0](PROPOSTA_ARQUITETURAL_V1.md). Decisões técnicas preliminares discutidas pelo responsável; sujeitas à revisão do orientador. **Sem firmware nesta etapa.**

## 1. Escopo e restrições

O LoRa-TvBox é uma rede de **store-carry-forward** entre embarcações amazônicas para registros ambientais de temperatura, CO, CO₂ e GPS. Encontros não têm duração conhecida e podem ocorrer em qualquer direção de deslocamento. O objetivo é que dados próprios e recebidos de terceiros alcancem gateways terrestres mesmo sem o barco de origem encontrá-los.

- **Incluído na implementação prevista:** ESP-IDF, Heltec LoRa V4/rádio SX1262, descoberta, autenticação, sessão LoRa P2P, envio e recebimento de registros, limites de buffer, interface abstrata de datalogger, ACKs de gateway e telemetria de rádio.
- **Contexto arquitetural, fora da fase atual:** aquisição física e calibração de sensores, escolha e software da TV Box/microSD, integração serial/SD concreta, backend dos gateways, internet/serviço central e interface web.
- **Rádio:** half-duplex, uma sessão ativa por transceptor. LoRaWAN não será a pilha de rede do baseline P2P.
- **Parâmetros RF:** banda, potência, SF, BW, CR, canal e antena dependem de revisão exata da Heltec, homologação e ensaios; não herdar parâmetros do código Arduino legado.

## 2. Topologia

```mermaid
flowchart LR
  A["Barco A"] <-->|"LoRa P2P"| B["Barco B"]
  B <-->|"LoRa P2P"| C["Barco C"]
  B -->|"upload"| G1["Gateway terrestre G1"]
  C -->|"upload"| G2["Gateway terrestre G2"]
  G1 -->|"internet"| S[("Servidor central")]
  G2 -->|"internet"| S
```

Os **barcos** são nós móveis simétricos: todos podem coletar, transportar e retransmitir registros. Os **gateways** permanecem em terra, têm internet e atuam como pontos de coleta. A base **centralizada**, aprovada como proposta de arquitetura, reúne e deduplica as medições recebidas de todos os gateways. A comunicação entre barcos independe de internet ou gateway próximo.

## 3. Identidade e prioridade dos dados

Cada barco possui um `node_id` persistente; cada registro possui `record_id = (origin_node_id, sequence)` com sequência persistente e sem reutilização após reinício. `sender_node_id` identifica quem transmite no salto atual, e não substitui a origem imutável. A deduplicação compara `record_id`, não valores de sensores, pois leituras idênticas podem ser amostras válidas.

A prioridade entre **todas as origens** é do timestamp de captura **mais recente para o mais antigo**, usando hora UTC do GPS quando válida. Se o GPS estiver temporariamente indisponível, utilizar o relógio local previamente sincronizado e marcar horário estimado; sem horário confiável, reter e marcar o registro, com política de ordenação a definir.

## 4. Descoberta e estabelecimento de sessão

- **Barcos:** beacon nominal a cada **10 s**, com jitter aleatório **±2 s**.
- **Gateways:** beacon nominal a cada **5 s**, com jitter **±1 s**.
- **Recepção ociosa:** permanecer disponível para escuta conforme orçamento energético a determinar.
- **Ao ouvir um par:** iniciar handshake **sem janela obrigatória** de descoberta. Conflitos e anúncios simultâneos exigem backoff aleatório e desempate por IDs.
- **Sessões:** apenas **uma por rádio**. Gateways têm prioridade e são procurados em **janelas periódicas coordenadas de escuta** durante sessões barco–barco; interrupção apenas em ponto seguro.
- **Cooldown:** após uma sessão **concluída** com um barco, aplicar espera por ID antes de nova sessão com o mesmo vizinho. A perda abrupta de contato terá recuperação que não imponha automaticamente cooldown completo. Gateways não estão sujeitos a esse limite.

Os intervalos são **parâmetros iniciais de teste**, não promessas de latência. Seu uso depende do tempo no ar, canal ocupado, quantidade de dispositivos, legislação e energia. Frequência das janelas de escuta e cooldown **não estão definidas**.

## 5. Sessão barco–barco

1. Descoberta e autenticação por PSK sem revelar a chave pelo rádio.
2. Abertura de sessão única e snapshot lógico dos registros disponíveis naquele início; novos registros não entram nessa sessão.
3. Cada barco ordena os registros próprios/de terceiros por recência, consulta o datalogger e inicia **envio direto**, **sem inventário ou pedido prévio obrigatórios**.
4. Troca bidirecional com **turnos alternados de pequenos lotes**. **Cada pacote LoRa leva um registro**, sujeito a validação de tamanho do payload.
5. RX valida e encaminha rapidamente o registro ao buffer de entrada; o datalogger recebe/persiste e trata duplicatas **de forma assíncrona**, sem bloquear a escuta por consulta a toda a base.
6. A comunicação barco–barco é **best-effort**: não exigir retransmissão imediata nem recebimento de ACK durável por registro. O barco remetente mantém seu exemplar.
7. Encerrar ao terminar snapshot/limite de sessão, perder contato ou detectar gateway prioritário. No próximo encontro começar novamente pelos dados recentes, **sem cursor persistente por vizinho**.

**Trade-off assumido:** envios duplicados e recomeços pelos recentes podem impedir que parte do histórico antigo seja disseminada. Evitaremos inventários complexos no baseline e mediremos o custo; otimizações por comparação de IDs podem ser avaliadas depois. **Não prometer convergência integral de bases em um encontro curto.**

## 6. Encontro com gateway e descarregamento

- Ao detectar gateway autorizado, priorizar o contato terrestre e iniciar a transferência do **acervo completo** que ainda estiver no barco, incluindo dados de outras embarcações, mais recentes primeiro.
- Gateway persiste os registros de modo **durável e idempotente**; autentica ACKs vinculados a IDs exatos. Duplicata já persistida pode ser confirmada como existente.
- Só **após ACK válido do gateway** o barco autoriza exclusão **dos registros explicitamente confirmados**. Falta de ACK, interrupção ou erro de gravação preserva os pendentes.
- O gateway mantém uma **fila persistente** para sincronização pela internet à **base central compartilhada** e recebe a confirmação de upload remotamente. O ACK LoRa **não depende da latência da internet**, mas não deve ocorrer antes de persistência local confiável.
- Recuperação de reinícios deve impedir perda de dados entre confirmação ao barco e entrega ao servidor central.
- Um barco que já apagou uma medição pode recebê-la novamente de outro barco: índice compacto de recibos/tombstones é uma **otimização possível, não requisito aprovado**.

## 7. Armazenamento e responsabilidades

| Módulo lógico | Responsabilidade |
|---|---|
| Radio HAL | Configurar SX1262, interrupções, TX/RX, RSSI/SNR, potência e front-end específico da revisão |
| Discovery | Beacons, jitter, escuta, backoff e identificação de tipo de vizinho |
| Session Manager | Handshake PSK, chave de sessão, arbitragem, turnos, gateway prioritário, timeout/cooldown |
| Exchange | Snapshot, ordenação, pequenos lotes, um registro por pacote, recepção best-effort |
| RX Buffer / Store Interface | Buffer limitado, encaminhamento ao datalogger, confirmação de persistência quando exigida, consulta ordenada/exclusão |
| Gateway Upload | Coleta integral, ACK durável/autenticado, atualização de registros confirmados |
| Telemetry | Descoberta, tempo no ar, perdas, registros úteis/duplicados, energia e eventos de falha |

**Datalogger físico pendente:** TV Box com Linux/SQLite **ou** microSD conectado à Heltec. Não fazer da RAM do ESP32 um banco de histórico. A interface deve possibilitar armazenar registros de várias origens, consultar por recência, localizar IDs e remover exatamente os registros descarregados. Precisamos definir o comportamento sob lotação, atraso de gravação e queda de energia independentemente da tecnologia escolhida.

## 8. Segurança aceita para o protótipo

Uma **chave pré-compartilhada (PSK)** por rede comprova posse do segredo de grupo na negociação, não identidade individual de forma forte. IDs continuam distintos. A sessão deriva material criptográfico temporário de PSK e nonces para autenticar/integrar mensagens, especialmente confirmações de gateway, com proteção contra replay.

**Não há criptografia de confidencialidade das medições nem assinatura de ponta a ponta por registro** nesta versão. Um nó autorizado com PSK pode tentar falsificar outro ID ou adulterar dados alheios. Essas limitações ficam explícitas no risco técnico, sem prometer proteção inexistente.

## 9. Questões pendentes e limites

- Armazenamento TV Box/microSD, autonomia energética, taxa de aquisição e tamanho de registro.
- Versão/variante da Heltec, legalidade RF, parâmetros LoRa, potência, antena, taxa e alcance efetivos.
- Política de lotação de buffers, fallback do GPS, concretização da sessão/ACK, quantidade de gateways e carga simultânea.
- Duração exata dos beacons sob perfis físicos lentos, cooldown, janelas de escuta, autenticação/MAC/KDF e regras de revogação da PSK.

Consultar [DECISIONS.md](DECISIONS.md), [PROTOCOL.md](PROTOCOL.md) e [VALIDATION.md](VALIDATION.md). Os parâmetros ainda abertos **não devem ser inventados** durante a implementação.
