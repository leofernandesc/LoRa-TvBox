# Registro de decisões (ADR leve) — v0.1

Legenda: **CONFIRMADO** = requisito do usuário/professor; **PROPOSTO** = hipótese de arquitetura aguardando revisão; **ABERTO** = necessidade de decisão; **ADIADO** = fora da fase atual.

## A. Compromissos já conhecidos

| ID | Status | Decisão/limite | Justificativa |
|---|---|---|---|
| D-001 | CONFIRMADO | Placa **Heltec LoRa V4** disponível; família **ESP32-S3 + SX1262** para WiFi LoRa 32 V4 segundo fabricante | Subvariante R2/R8, revisão e frequência de hardware ainda a verificar |
| D-002 | CONFIRMADO | Firmware em ESP-IDF, não Arduino | Diretriz de desenvolvimento |
| D-003 | CONFIRMADO | Foco atual apenas na parte LoRa/DTN | Evitar antecipar TV-Box |
| D-004 | CONFIRMADO | Embarcações emitem sinal de descoberta periodicamente | Descrição do orientador |
| D-005 | CONFIRMADO | Troca entre barcos é bilateral, mais recentes primeiro | Descrição do orientador |
| D-006 | CONFIRMADO | Gateway **fixo em terra firme**, por exemplo porto ou vila | Esclarecimento do projeto |
| D-008 | CONFIRMADO | Gateway recebe **todo o acervo**, próprio e de terceiros, com objetivo de descarga integral | Esclarecimento do projeto; confirmação durável e retentativa de carga parcial propostas |
| D-009 | CONFIRMADO | Cada embarcação possui ID; registro conserva ID da origem em toda retransmissão | Esclarecimento do projeto |
| D-010 | CONFIRMADO | Encontros barco–barco têm **duração imprevisível**; não assumir janela mínima | Trajetórias opostas, paralelas ou transversais |
| D-011 | CONFIRMADO | Prioridade real do sistema é a **atualidade ambiental**: dados mais recentes primeiro | Esclarecimento do projeto |
| D-007 | CONFIRMADO | Contato pode terminar com sincronização parcial | Restrição expressa pelo orientador |
| D-012 | **PREFERÊNCIA CONFIRMADA PELO RESPONSÁVEL** | **Após descarregar no gateway, apagar localmente os registros com confirmação válida de armazenamento durável**, próprios e de terceiros | Evita acúmulo de dados antigos; implementar remoção somente por registro confirmado, com segurança contra falhas; revisar com orientador se necessário |
| D-013 | CONFIRMADO | Gateways **fixos em terra firme possuem conexão à internet** e podem compartilhar informações independentemente da distância geográfica | Esclarecimento do responsável do projeto |

## B. Propostas para discussão

| ID | Status | Proposta | Alternativa / risco |
|---|---|---|---|
| P-001 | **RECOMENDADO; AGUARDA ACEITE** | Comunicação raw LoRa ponto-a-ponto, protocolo próprio | LoRaWAN não oferece sincronização direta end-device↔end-device e pressupõe infraestrutura de rede |
| P-002 | PROPOSTO | Nós móveis simétricos: cada barco transmite, recebe e armazena dados alheios | Papel fixo anterior é incompatível com a meta |
| P-003 | PROPOSTO | Antientropia: comparar inventários, solicitar apenas faltantes | Broadcast cego desperdiça tempo de contato |
| P-004 | PROPOSTO | ACK barco↔barco não remove cópia local | Preserva capacidade de replicação e tolerância a perdas |
| P-005 | PROPOSTO | Sessão com alternância de sentido e orçamento por turno | LoRa é half-duplex; evitar monopólio de um nó |
| P-006 | PROPOSTO | **Reconciliação incremental** com inventários paginados da amostra mais recente para a mais antiga, possibilitando transmitir dados antes de listar toda a base | Inventários completos gastariam contatos curtos; política antistarvation ainda não aprovada |
| P-007 | PROPOSTO | Gateway confirma cada registro após commit durável | Reduz falsos positivos de coleta |
| P-008 | PROPOSTO | Inicialmente RF fixo e medir; adaptação de SF/BW/TP depois | Simplifica descoberta e avaliação inicial |
| P-009 | PROPOSTO | Um encontro/sessão por transceptor de cada vez | Simplicidade do MVP; estudar disputa com >2 barcos |
| P-010 | PROPOSTO | Identificador persistente (origin, epoch, sequence) | Evita colisão de IDs após reinício |
| P-011 | PROPOSTO | Contratos de armazenamento no ESP32, implementação em mock | Isola rádio da futura TV-Box |
| P-012 | PROPOSTO | Gateways sincronizam assincronamente com **base/serviço central comum**, usando filas persistentes e deduplicação por `record_id` | Evita malha N×N de gateways, mas depende de infraestrutura central e proteção contra falhas |
| P-013 | PROPOSTO | ACK ao barco somente após commit durável local do gateway; confirmação distinta após entrega à base central | Contato LoRa é imprevisível; exige armazenamento seguro no gateway até sincronização remota |

## C. Perguntas que bloqueiam detalhes de implementação

| ID | Prioridade | Pergunta | Efeito na arquitetura |
|---|---|---|---|
| Q-001 | **Resolvida parcialmente** | Heltec LoRa V4 informada: para WiFi LoRa 32 V4, **ESP32-S3 + SX1262**. Confirmar V4 R2/R8, revisão e variante de RF impressas | HAL, alimentação do front-end RF, GPIO, driver, memória |
| Q-002 | **Resolvida** | Gateway recebe **todo o acervo disponível** no barco, inclusive registros de terceiros | Confirmado; não confundir origem com transportador |
| Q-003 | **Diretriz definida; detalhes abertos** | O barco **pode excluir** cópias de registros próprios/de terceiros **após confirmação durável do gateway**. Não apagar dados não confirmados nem após ACK de outro barco | Definir recibos, recuperação após reinício, autenticação de gateway e regras de múltiplos gateways |
| Q-004 | **Resolvida parcialmente** | Duração de contato é **imprevisível**; **quantos barcos podem estar simultaneamente audíveis?** | Não projetar por duração presumida; concorrência segue em aberto |
| Q-005 | Alta | Intervalo de aquisição dos sensores e tamanho/idade máxima do histórico? | Inventários, memória, ToA e capacidade |
| Q-006 | Alta | Energia disponível: alimentação permanente da embarcação ou nó a bateria? | RX contínua versus duty-cycle |
| Q-007 | **Resolvida parcialmente** | Gateways **terão conexão à internet e podem se comunicar entre si à distância**. Resta confirmar **base central compartilhada** (recomendada), quantidade de gateways e rádios | Deduplicação global e entrega sem deslocamento de barco entre gateways |
| Q-008 | Alta | Quem define horário absoluto: GPS integrado, módulo externo ou TV-Box? Como representar perda de fix? | Ordenação “mais recente primeiro” |
| Q-009 | Alta | É exigida autenticação criptográfica de barcos/gateways e proteção de localização? | Frame, chaves, memória e overhead |
| Q-010 | Alta | Há meta mensurável de alcance, taxa de entrega, consumo ou taxa de coleta? | Critérios experimentais |
| Q-011 | Alta | Qual banda/canais/potência permitidos para módulos e antenas homologados no local de testes? | Configuração RF e legalidade |
| Q-012 | Média | Qual limite de retransmissões e tempo máximo de sessão, e como evitar inanicação dos dados antigos? | Fairness/limites |
| Q-013 | Média | A base é monotônica durante o encontro ou aceita novos registros até o encerramento? | Definição de “sincronizado” |
| Q-014 | Média | O gateway deve enviar confirmações de upload agregadas ou individuais? | ToA e persistência |
| Q-015 | Média | O projeto pretende publicar artigo com baseline comparativo (flooding, FIFO, sem inventory etc.)? | Plano de métricas e experimentos |

## D. Fora do escopo agora

TV-Box, SQLite, framing serial, drivers dos sensores, interface web, sincronização por internet, roteamento até gateway sem contato direto, otimização LoRaBB e implantação permanente.

## E. Política de mudanças

Cada decisão aprovada pela equipe/orientador deve ganhar data, status **ACEITO** e explicação curta com trade-off. Não transformar linhas PROPOSTO em especificação obrigatória antes da validação. Revisar README e PROTOCOL ao aceitar cada decisão.

**Próxima discussão sugerida:** confirmar se o usuário deseja **base central única** para todos os gateways ou sincronização distribuída direta entre eles. Uma vez decidido, detalhar a semântica do ACK: recomendado ACK de gateway após persistência local durável e confirmação separada de sincronização na base central, sem condicionar a sessão LoRa à latência da internet. O desenvolvimento permanece focado apenas em LoRa/ESP-IDF.
