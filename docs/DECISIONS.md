# Registro de decisões arquiteturais — v1.0

**Data da consolidação:** 16/10/2026.  
**Significado de “acordado”:** definição debatida e aprovada pelo responsável nesta conversa; **ainda sujeita à validação do orientador**. **“Preliminar”** indica valor para experimentar, não resultado medido. **“Em aberto”** não deve ser preenchido por suposição.

Documento-síntese: [Proposta Arquitetural v1.0](PROPOSTA_ARQUITETURAL_V1.md).

## A. Decisões acordadas para a proposta

| ID | Tema | Decisão |
|---|---|---|
| D-001 | Hardware e firmware | Heltec LoRa V4 como placa disponível; WiFi LoRa 32 V4 supostamente ESP32-S3/SX1262, revisão a confirmar; usar ESP-IDF nativo, não Arduino |
| D-002 | Rede | **LoRa P2P** com protocolo DTN próprio para barco↔barco e barco→gateway, sem LoRaWAN no baseline |
| D-003 | Topologia | Barcos móveis equivalentes trocam dados; gateways são **fixos em terra** |
| D-004 | Objetivo | Cada barco transporta registros próprios e de outros barcos; prioridade aos **mais recentes** |
| D-005 | Encontros | Contato imprevisível, trocas parciais válidas; negociação começa **imediatamente** ao detectar um vizinho |
| D-006 | Descoberta | Beacons periódicos; valores iniciais **10 s ±2 s** por barco e **5 s ±1 s** por gateway (experimentais) |
| D-007 | Sessões | SX1262 half-duplex, **uma sessão por rádio**; pequenos lotes com turnos alternados |
| D-008 | Transporte | **Um registro por pacote LoRa**, sujeito ao payload efetivo; tamanho dos lotes a medir |
| D-009 | Recência na sessão | Snapshot inicial do acervo por ordem recente→antigo; novos dados entram em sessão seguinte |
| D-010 | Baseline barco↔barco | **Envio direto (push)**, sem inventário inicial ou pedido de IDs obrigatórios; transmissão **best-effort**, sem retransmissão imediata obrigatória |
| D-011 | Recepção/datalogger | Encaminhar rapidamente a buffer limitado e datalogger; **deduplicar assincronamente** sem bloquear RX; histórico não fica integralmente no ESP32 |
| D-012 | Reencontros | Recomeçar pelos recentes; **sem cursor persistente por vizinho**; cooldown após sessão concluída com mesmo barco, tempo a definir |
| D-013 | Gateway prioritário | Gateway tem prioridade sobre sessão barco–barco; usar **janelas periódicas de escuta** durante sessão; transição em ponto seguro |
| D-014 | Identidade de registro | `record_id` = (ID de origem, contador sequencial **persistente**), sem confundir ID de origem com transmissor |
| D-015 | Tempo | GPS fornece referência principal UTC; relógio local sincronizado para perdas temporárias, marcado como estimativa |
| D-016 | Upload gateway | Gateway coleta **todo** acervo próprio/de terceiros e persiste antes de ACK; descarregamento pode ser parcial se o contato cair |
| D-017 | Exclusão local | **Somente ACK autenticado e durável do gateway** autoriza excluir os `record_id` confirmados no barco |
| D-018 | Backend de gateways | Gateways têm internet; **base central compartilhada**; sincronização assíncrona por fila persistente; ACK LoRa ocorre depois do commit local, sem esperar a nuvem (**opção A**) |
| D-019 | Credenciais | PSK **comum à rede** para handshake offline; IDs separados por dispositivo; chave temporária derivada por sessão |
| D-020 | Proteções | Autenticidade/integridade de mensagens e proteção anti-replay; **sem confidencialidade** dos dados ambientais nesta versão |
| D-021 | Origem criptográfica | **Sem assinatura fim a fim por registro**; autenticam-se os saltos, aceitando limitações se nó autorizado for comprometido |
| D-022 | Limite do projeto atual | Foco no **firmware LoRa/DTN em ESP-IDF**; sensor/datalogger concreto, internet e frontend não serão implementados agora |

## B. Parâmetros preliminares, não congelados

| Assunto | Ponto de partida | Critério para ajuste |
|---|---|---|
| Beacons de embarcação | 10 s ±2 s | Tempo no ar, colisões, consumo, contatos reais, regulação |
| Beacons de gateway | 5 s ±1 s | Ocupação RF, densidade de barcos, capacidade/energia, regulação |
| Pequenos lotes | Alternar A→B e B→A | Tempo no ar, perdas, tempo de contato |
| Janelas de escuta | Periódicas durante encontro barco–barco | Detecção do gateway versus throughput |
| Cooldown | Apenas após sessão concluída com mesmo barco | Duplicação, tempo de permanência em alcance e chance de reencontro |

Não confundir parametrização inicial com garantia de latência/alcance; o intervalo de beacon pode se tornar inviável em perfis SF muito lentos ou canais congestionados.

## C. Decisões explicitamente em aberto

| ID | Pendência | Encaminhamento |
|---|---|---|
| Q-001 | **TV Box Linux/SQLite ou cartão microSD como datalogger?** | Conversar com orientador, avaliar esforço, consumo e confiabilidade |
| Q-002 | **Fonte de energia/autonomia** da eletrônica em cada barco | Identificar bateria da embarcação, alimentação própria ou solar |
| Q-003 | **Revisão/variante e pinagem** exata da Heltec LoRa V4 | Inspecionar hardware físico/manual antes de driver |
| Q-004 | **Banda, potência e parâmetros RF** legais e adequados ao rio | Verificar homologação/regulação, depois medir ToA/PDR |
| Q-005 | **Frequência de amostragem**, tamanho do registro e volume de histórico | Alinhar com objetivo científico |
| Q-006 | **Formato binário** do protocolo, tamanho de lote, confirmação de controle, fragmentação, temporizações | Especificar após validação conceitual |
| Q-007 | **Buffer cheio, datalogger indisponível**, quedas de energia e descarte seguro | Ensaiar e definir política sem perda silenciosa |
| Q-008 | **Fallback de ordenação** para registros sem horário GPS confiável | Definir ordenação determinística e indicador de validade |
| Q-009 | **Credencial PSK**: formato de handshake, MAC/KDF, distribuição/renovação de segredo | Especificar com modelo de ameaça mínimo |
| Q-010 | **Metas e campo experimental**: número de barcos/gateways, alcance, entrega, energia | Validar com orientador |
| Q-011 | **Estratégia de prevenção de duplicatas já descarregadas** (tombstones opcionais) | Avaliar depois de medir recirculação |
| Q-012 | Configuração e persistência interna do **gateway terrestre** antes da subida pela internet | Backend fora do escopo imediato |

## D. Alternativas não escolhidas para o baseline

- **LoRaWAN:** inadequado como substituto direto para sessões P2P barco–barco; pode ser reavaliado em soluções híbridas futuras.
- **Troca prévia de inventários / pedidos de IDs:** foi discutida, mas preferiu-se **envio direto** para reduzir negociação inicial. Pode ser comparada em artigo posterior.
- **ACK/ARQ obrigatório entre barcos:** dispensado para disseminação oportunista *best-effort*.
- **Cursor durável por vizinho:** descartado em favor de recomeçar pelos dados recentes e aplicar cooldown.
- **Assinatura fim a fim e criptografia dos dados:** adiadas deliberadamente.
- **LoRaBB/adaptação RF:** referência de estudos futuros, não requisito do MVP.

## E. Governança de alterações

Apenas após revisão conjunta/orientador, implementar ou alterar decisões em lotes coerentes e **um commit por entrega consolidada**, evitando commits isolados por arquivo. Antes de codificar, conferir compatibilidade entre README, ARCHITECTURE, PROTOCOL e VALIDATION. Não iniciar firmware ou configurações RF baseando-se em valores ainda abertos.
