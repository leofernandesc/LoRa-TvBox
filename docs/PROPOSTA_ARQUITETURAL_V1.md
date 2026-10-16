# LoRa-TvBox — Proposta arquitetural v1.0

**Data:** 16 de outubro de 2026  
**Finalidade:** apresentação e validação conceitual com o orientador  
**Status:** decisões preliminares alinhadas durante o planejamento; **não representam homologação do orientador nem firmware implementado**.

## 1. Contexto e objetivo

Embarcações que percorrem rios amazônicos produzem medições ambientais georreferenciadas — incluindo temperatura, CO, CO₂ e posição GPS — em regiões onde não se pode pressupor internet ou comunicação contínua. Dois barcos podem se encontrar por períodos imprevisíveis, seja em sentidos opostos, paralelos ou em cruzamentos de rotas.

Propomos uma **rede tolerante a atrasos e desconexões (DTN)** sobre **LoRa ponto a ponto (P2P)**. Cada embarcação coleta e carrega seus próprios registros, recebe registros de outras embarcações e os transporta até um **gateway fixo em terra firme**, localizado, por exemplo, em porto ou comunidade ribeirinha. O objetivo é ampliar as oportunidades de coleta no sistema central mesmo quando o barco de origem nunca passa perto de um gateway.

**Escopo atual do desenvolvimento:** comunicação LoRa/DTN em **ESP-IDF**, utilizando a placa **Heltec LoRa V4** como referência (presumivelmente WiFi LoRa 32 V4, ESP32-S3/SX1262; confirmar variante/revisão). A integração concreta com sensores, datalogger, serviços de internet e plataforma de visualização não será implementada nesta primeira etapa.

## 2. Arquitetura geral

```mermaid
flowchart TB
    A["Barco A<br/>Heltec V4 + datalogger"]
    B["Barco B<br/>Heltec V4 + datalogger"]
    C["Barco C<br/>Heltec V4 + datalogger"]
    G1["Gateway terrestre 1<br/>recepção e armazenamento persistente"]
    G2["Gateway terrestre 2<br/>recepção e armazenamento persistente"]
    S[("Servidor / base de dados central")]

    A <-->|"LoRa P2P: troca oportunista"| B
    B <-->|"LoRa P2P: troca oportunista"| C
    B -->|"LoRa P2P: descarregamento"| G1
    C -->|"LoRa P2P: descarregamento"| G2
    G1 -->|"Internet: sincronização assíncrona"| S
    G2 -->|"Internet: sincronização assíncrona"| S
```

A rede **não exige conectividade fim a fim** entre barco e servidor. Os barcos são nós móveis equivalentes: todos podem originar, receber, armazenar e retransmitir medições. O gateway é um **coletor terrestre**, não uma embarcação. Os gateways possuem acesso à internet e encaminham os registros para **uma base central compartilhada**, com deduplicação global.

LoRaWAN não é a opção inicial: sua arquitetura convencional não oferece diretamente as sessões barco–barco exigidas pelo projeto. A comunicação P2P usa um protocolo próprio, sobre o rádio half-duplex SX1262; cada transceptor participa de **uma sessão ativa por vez**.

## 3. Encontro entre embarcações

**Descoberta.** Os barcos anunciam presença por *beacons* periódicos. Proposta inicial: **10 segundos entre beacons de embarcação, com jitter de ±2 s**. Quando outro barco compatível é detectado, a negociação começa sem uma janela obrigatória de espera; colisões ou início simultâneo exigirão desempate por ID e atrasos aleatórios.

**Autenticação.** Antes de trocar registros, ambos demonstram conhecer uma **chave pré-compartilhada da rede (PSK)**. O handshake estabelece uma chave de sessão para autenticar e proteger a integridade das mensagens e impedir replay; o conteúdo ambiental **não será criptografado** na primeira versão.

**Troca oportunista.** No começo de cada sessão, cada lado define uma **visão estável (snapshot)** de seus registros disponíveis, ordenada do **mais recente para o mais antigo**, incluindo dados próprios e de terceiros. Registros novos coletados durante o encontro serão considerados em sessões posteriores. A troca é **bidirecional e alternada em pequenos lotes**, com **um registro por pacote LoRa**. O tamanho dos lotes será escolhido experimentalmente.

**Simplicidade do baseline.** Os registros são enviados **diretamente, sem troca prévia obrigatória de inventários**. O receptor encaminha os pacotes validados a um buffer curto para o datalogger e pode realizar **deduplicação assíncrona**, em paralelo à comunicação. Duplicatas consomem tempo no rádio, uma limitação deliberada dessa primeira versão. Não exigiremos retransmissão imediata de registro perdido entre barcos: o enlace é *best-effort*. O emissor **não apaga** sua cópia por ter transmitido a outro barco.

**Fim e reencontro.** Uma sessão termina por esgotamento da visão disponível, timeout, perda de contato ou prioridade de gateway. O progresso de transmissão não é persistido por vizinho; um reencontro recomeça pelos registros mais recentes. Para reduzir sessões repetitivas entre barcos que navegam juntos, haverá **cooldown por vizinho após uma sessão concluída**, com duração a definir. Interrupções imprevistas terão tratamento diferenciado.

**Prioridade de gateway.** O gateway tem prioridade sobre uma sessão barco–barco. Durante esta última, **janelas periódicas coordenadas de escuta** permitem descobrir gateways; a transição acontece em ponto seguro, sem cortar um pacote em transmissão. As janelas e o intervalo de escuta ainda dependem de testes.

## 4. Identidade, tempo e armazenamento

Cada barco terá **ID persistente próprio**. Cada medição terá um **record_id** único formado por **ID da embarcação de origem + sequência persistente**; esse ID não muda nas retransmissões. O ID do barco que envia o pacote em determinado salto é um campo **separado**, preservando o verdadeiro produtor dos dados.

A ordenação usa horário **UTC do GPS** quando válido. Na perda temporária da referência GPS, utiliza-se relógio local sincronizado anteriormente, marcado como estimado. Sem referência temporal válida, o dado é conservado com indicação de horário desconhecido; sua posição na fila exigirá regra de fallback.

O armazenamento de longo prazo **não será a RAM do ESP32**. Existem duas alternativas ainda em discussão com o orientador: **TV Box com Linux enxuto e SQLite** ou **cartão microSD acessado pela Heltec**. O firmware de rádio deve depender de uma **interface abstrata de datalogger**, permitindo consulta de registros, gravação, deduplicação e exclusão após recibo válido sem fixar o hardware agora. Buffers transitórios são limitados; lotação e falhas de escrita serão avaliadas nos testes.

## 5. Descarregamento e infraestrutura terrestre

Ao detectar um gateway autenticado, a embarcação busca **descarregar todo o seu acervo**, incluindo medições recebidas de terceiros. O upload será confiável: os dados sem confirmação permanecem pendentes para outra oportunidade.

Foi aprovada a **confirmação em dois níveis**:

1. **Gateway → barco (LoRa):** após gravar duravelmente cada registro ou conjunto explicitamente identificado, o gateway envia um ACK autenticado. **Apenas registros efetivamente confirmados** podem ser excluídos do datalogger da embarcação.
2. **Servidor central → gateway (internet):** o gateway sincroniza sua fila persistente de forma assíncrona, inclusive quando a internet estiver temporariamente indisponível, e recebe a confirmação do servidor. Essa confirmação **não precisa ocorrer durante o contato LoRa**.

O servidor central reúne os registros de todos os gateways, deduplica pelo ID global e preserva a identificação do barco de origem. O gateway deve resistir a reinicializações entre o ACK local e a sincronização remota.

## 6. Segurança e limites assumidos

As embarcações e os gateways compartilham uma **PSK de rede**, mantendo IDs individuais. O handshake verifica **participação autorizada na rede**, mas uma PSK comum **não comprova individualmente a identidade anunciada**: quem conhece a chave pode tentar se passar por outro ID. Esse risco será documentado para o protótipo.

A integridade das mensagens de sessão e seus ACKs será autenticada; **não haverá confidencialidade dos valores e coordenadas via LoRa**, nem assinatura criptográfica de origem em cada registro. Um nó legítimo comprometido pode alterar registros de terceiros: limitação deliberada da versão inicial, que não deve ser confundida com integridade de ponta a ponta.

## 7. Validação inicial proposta

A arquitetura deverá demonstrar:

1. Troca bidirecional de pequenos lotes entre dois barcos, com registro mais recente primeiro, contatos interrompidos e deduplicação posterior.
2. Replicação em cadeia **A → B → C → gateway**, preservando origem e evitando perdas por ACK barco–barco.
3. Descarregamento completo ou parcial em gateway, com exclusão local **somente após ACK de persistência**; testes de ACK perdido e reinicialização.
4. Gateway offline da internet mantendo dados com segurança e enviando posteriormente à base central sem duplicar registros.
5. Descoberta por beacons, colisões, reencontros/cooldown, gateway prioritário e diferentes durações de contato.

Métricas a levantar: tempo de descoberta, número de registros úteis por encontro, idade dos dados transmitidos, duplicatas, perda de pacotes, tempo no ar, ocupação do rádio, energia e porcentagem de registros recebida no gateway. **Nenhum valor de alcance, vazão ou autonomia é apresentado como resultado já medido.**

## 8. Pendências para validação com o orientador

| Tema | Questão pendente |
|---|---|
| **Datalogger** | TV Box Linux/SQLite ou microSD; confiabilidade, custo energético, capacidade e integração |
| **Energia** | Alimentação pela embarcação ou sistema próprio; disponibilidade de bateria/solar |
| **Hardware RF** | Revisão/variante exata da Heltec V4, frequência homologada, antena, parâmetros SF/BW/CR/potência |
| **Aquisição** | Taxa dos sensores, tamanho real dos registros e limites de retenção |
| **Experimentos** | Alcance esperado, critérios quantitativos e condições de ensaio em rio |
| **Detalhes de implementação** | Formato do pacote, tamanho de lote, timeouts, cooldown, janelas de escuta, algoritmo MAC/KDF, fallback temporal |

Os valores **10 s ±2 s (barcos)** e **5 s ±1 s (gateways)** são parâmetros *iniciais* para teste, **não garantias de detecção** nem configurações RF homologadas. A conformidade de espectro e o tempo no ar precisam ser verificados.

---

**Síntese para o orientador:** propomos uma **DTN oportunista em LoRa P2P**, na qual barcos replicam dados recentes em sessões half-duplex de curta negociação, e gateways terrestres autenticados garantem o descarregamento durável e a posterior consolidação na internet. A solução de armazenamento será escolhida depois da análise com o orientador.

**Detalhamento complementar:** [Arquitetura](ARCHITECTURE.md) · [Protocolo](PROTOCOL.md) · [Decisões](DECISIONS.md) · [Validação](VALIDATION.md).
