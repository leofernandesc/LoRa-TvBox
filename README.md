# LoRa-TvBox — rede oportunista LoRa/DTN para embarcações

> **Branch de bancada:** ESP32-WROOM-32D / DevKit V1 + Ai-Thinker RA-02 (SX1278). Na Etapa 2B.2K foi concluído o primeiro enlace LoRa físico bidirecional: NODE_A→NODE_B e NODE_B→NODE_A receberam um PING de 15 bytes, CRC válido e peer/sequence corretos. Isso valida os dois sentidos nesta configuração curta de bancada; não é medição de EIRP, homologação nem caracterização de alcance. O histórico das etapas anteriores segue nos [relatórios](docs/) e [logs seriais](docs/bench-runs/2026-11-17/). A arquitetura Heltec V4/SX1262 abaixo permanece como referência final.

> **Estado:** proposta arquitetural v1.0 **para revisão pelo orientador**. Na bancada RA-02, a 2B.2M concluiu DATA/ACK físico; a 2B.2N validou a fila limitada; a 2B.2O validou recuperação NVS em NODE_A após reset e ciclo normal de alimentação; a 2B.2P implementou em software a inbox persistente do NODE_B e ACK durável, ainda sem validação física. Descoberta automática, encaminhamento DTN completo e gateway continuam pendentes.

> **Etapa 2B.2A:** naquela entrega, a infraestrutura RX e o polling de IRQ foram executados nas placas, mas ainda faltava receber um quadro real. A leitura física de FIFO foi validada depois, no enlace 2B.2K e na sessão PING/PONG 2B.2L. [Ver especificação](docs/BENCH_RA02_STAGE2B2A_LINK_RX.md), [resultado original](docs/BENCH_RA02_STAGE2B2A_RUN_2026-11-17.md) e [relatório físico 2B.2L](docs/BENCH_RA02_STAGE2B2L_FIRST_PHYSICAL_SESSION_2026-11-17.md).

> **Etapa 2B.2B validada em bancada:** plano de PINGs e cálculo de tempo no ar em memória, com até cinco quadros e intervalos limitados; builds e janela RX concluídos nos dois nós. **O firmware não transmite e não houve ensaio de enlace.** [Especificação e resultado do dry-run](docs/BENCH_RA02_STAGE2B2B_TX_DRYRUN.md).

> **Etapa 2B.2C (validada em 17/11/2026):** ambos os RA-02 verificaram 15 bytes da FIFO TX por SPI em standby, sem RF. [Relatório e logs](docs/BENCH_RA02_STAGE2B2C_RUN_2026-11-17.md).

> **Etapa 2B.2D validada em 17/11/2026:** FSM simulada passou nos testes host; em ambos os ESP32 o firmware registrou `planned=3 issued=0 completed=0`, fez RX por dez segundos, restaurou standby e verificou o staging da FIFO. A FSM embarcada ficou LOCKED e **nenhuma transmissão RF ocorreu**. [Especificação e relatório](docs/BENCH_RA02_STAGE2B2D_TX_FSM.md) e [logs](docs/bench-runs/2026-11-17/).

> **Etapa 2B.2E (código para validação):** verificador conservador de pré-TX: exige documentação RF e calcula margem de EIRP, mas **não autoriza nem inicia transmissão**. Sem evidências, o firmware reporta `RF PREFLIGHT BLOCKED`. [Especificação](docs/BENCH_RA02_STAGE2B2E_RF_PREFLIGHT.md).

> **Etapa 2B.2F (ponte RX em software):** o resultado de `ra02_radio_poll_frame` agora é convertido para eventos do `link_transport`, com interpretação e contadores comuns ao codec/tracker. Testes host cobrem o adaptador e os limites, mas **não houve nesta entrega recepção física, gravação de placas ou transmissão RF**. O backend TX embarcado permanece `UNSUPPORTED` e a FSM `LOCKED`. [Especificação e roteiro de validação](docs/BENCH_RA02_STAGE2B2F_RX_BRIDGE.md).

> **Etapa 2B.2G (sequência TX modelada, sem hardware):** backend de simulação do SX1278 exercita FIFO/IRQ/TxDone/standby e falhas de recuperação, excluído do firmware. **Não é driver de transmissão RF**; TX embarcado permanece indisponível. [Especificação](docs/BENCH_RA02_STAGE2B2G_TX_SHADOW.md).

> **Etapa 2B.2H (dossiê de laboratório):** registro das pendências de hardware, instrumentação, segurança, conformidade, gates cumulativos e formulário futuro do primeiro PING. **G1–G5 bloqueados; nenhuma transmissão autorizada ou executada.** [Dossiê de qualificação](docs/BENCH_RA02_STAGE2B2H_LAB_QUALIFICATION.md).

> **CI das 2B.2F–H:** testes host (13 grupos, incluindo sanitizadores) e builds ESP-IDF v5.5.6 NODE_A/NODE_B com auditoria ELF **PASS**. Não houve gravação, boot em placa ou pacote real nesta revisão. [Relatório e links das execuções](docs/BENCH_RA02_STAGE2B2_FGH_CI_RUN_2026-11-17.md).

> **Etapa 2B.2K (17/11/2026):** primeiro enlace físico bidirecional concluído. NODE_A e NODE_B transmitiram um quadro manual cada; os pares registraram `TxDone` e recepção física válida com CRC, sequência, peer, payload e métricas RSSI/SNR do driver. As imagens normais continuam com TX bloqueado; a imagem manual permite uma única tentativa explícita por boot. [Relatório, procedimento e logs](docs/BENCH_RA02_STAGE2B2K_FIRST_BIDIRECTIONAL_RF_LINK.md).

> **Etapa 2B.2L (17/11/2026):** uma sessão física PING/PONG passou entre NODE_A e NODE_B. `ARM` explícito em B e `START` manual em A produziram exatamente um PING e um PONG de 19 bytes; ambos os receptores validaram CRC, peer, sequência e nonce, e os dois transmissores receberam `TxDone`. Os rádios retornaram a standby sem retry. [Relatório e logs seriais](docs/BENCH_RA02_STAGE2B2L_FIRST_PHYSICAL_SESSION_2026-11-17.md). A validação curta não caracteriza alcance nem EIRP.

> **Etapa 2B.2M — DATA/ACK (17/11/2026):** além dos testes host, sanitizers, builds ESP-IDF v5.5.6 e auditoria dos perfis padrão, a sessão física passou nos dois sentidos: NODE_A enviou DATA `(1,1)` com `LTV2B2M:HELLO`, NODE_B validou e enviou ACK, e NODE_A validou esse ACK. Cada rádio registrou TxDone/RxDone, CRC válido e uma tentativa. O ACK comprova validação em RAM, não persistência; esse ensaio curto não mede alcance ou EIRP. Os firmwares padrão continuam TX bloqueados. [Especificação](docs/BENCH_RA02_STAGE2B2M_DATA_ACK.md), [validação de software](docs/BENCH_RA02_STAGE2B2M_SOFTWARE_VALIDATION.md), [relatório físico e logs](docs/BENCH_RA02_STAGE2B2M_PHYSICAL_RUN_2026-11-17.md) e [procedimento repetível](docs/BENCH_RA02_STAGE2B2M_PHYSICAL_PROCEDURE.md).

> **Etapa 2B.2N — fila local em RAM (18/11/2026): PASS funcional.** NODE_A enfileirou `(1,1)` e `(1,2)`, enviou a mensagem 2, NODE_B validou DATA e respondeu com ACK, e NODE_A marcou `(1,2)` como `ACKED_VOLATILE`, mantendo ambos os itens. A cada TX o rádio retornou a standby verificado e depois RX contínuo; RX é o estado ocioso intencional para sessões manuais futuras. **Não houve readback final de `RegOpMode=0x89` após a consulta.** Não há persistência após reset. [Especificação e procedimento](docs/BENCH_RA02_STAGE2B2N_QUEUE.md), [validação de software](docs/BENCH_RA02_STAGE2B2N_SOFTWARE_VALIDATION.md) e [relatório físico e logs](docs/BENCH_RA02_STAGE2B2N_PHYSICAL_RUN_2026-11-18.md).

> **Etapa 2B.2O — persistência local da fila (18/11/2026): PASS em software/build e validação física do NODE_A.** Snapshots versionados no NVS local sobrevivem ao reset normal e a um ciclo normal de alimentação; três mensagens foram recuperadas com IDs, destino, estado e comprimento preservados, e `next_sequence=4`. O app foi gravado somente na faixa `0x10000`, sem alterar a NVS ou a tabela de partições. Não houve transmissão RF. A semântica de `ACKED_VOLATILE` não mudou; a mensagem continua retida até `DROP`. Permanecem sem teste cortes durante `nvs_commit`, brownout, endurance e persistência remota. [Contrato e procedimento](docs/BENCH_RA02_STAGE2B2O_PERSISTENT_QUEUE.md), [validação de software](docs/BENCH_RA02_STAGE2B2O_SOFTWARE_VALIDATION.md), [revisão de engenharia](docs/BENCH_RA02_STAGE2B2O_ENGINEERING_REVIEW.md) e [resultado físico com logs](docs/BENCH_RA02_STAGE2B2O_PHYSICAL_VALIDATION_2026-11-18.md).

> **Etapa 2B.2P — inbox persistente no NODE_B (19/11/2026): PASS em software/build; hardware pendente.** O tipo experimental `ACK_DURABLE` (`0x05`) é distinto do ACK volátil `0x04` e só pode ser preparado depois que a DATA for persistida e `nvs_commit` concluir. A inbox usa namespace `ltv_inbox`, deduplica `(origin_id, sequence)` e preserva dados em snapshots v2; o decoder ainda aceita snapshots v1 da fila local. O NODE_A mantém a própria cópia como `ACKED_DURABLE` até `DROP`. Testes host e ASan/UBSan, quatro builds e quatro auditorias ELF passaram; nenhum firmware foi gravado e nenhum RF foi transmitido nesta etapa. [Contrato/procedimento físico futuro](docs/BENCH_RA02_STAGE2B2P_PERSISTENT_RECEIVER_INBOX.md) e [validação em software](docs/BENCH_RA02_STAGE2B2P_SOFTWARE_VALIDATION.md).

## Documento principal

**[Ler a Proposta Arquitetural v1.0](docs/PROPOSTA_ARQUITETURAL_V1.md)** — síntese objetiva dos componentes, fluxos de comunicação, decisões arquiteturais e pendências para discutir com o orientador.

## Visão geral

Embarcações de rios amazônicos geram medições ambientais georreferenciadas (temperatura, CO, CO₂, GPS) e podem ficar muito tempo sem internet. Elas trocam registros de modo oportunista e transportam informações próprias e de terceiros até **gateways fixos em terra**, instalados em portos ou comunidades. Os gateways gravam os dados localmente e sincronizam uma **base central pela internet**.

- **Hardware de referência:** Heltec LoRa V4 (a confirmar variante/revisão WiFi LoRa 32 V4; ESP32-S3 + SX1262).
- **Implementação atual prevista:** ESP-IDF nativo; **LoRa P2P**, não LoRaWAN; protocolo **DTN** próprio.
- **Descoberta:** beacons iniciais **10 s ±2 s** nos barcos e **5 s ±1 s** nos gateways; estabelecimento imediato de sessão após detecção. Tempos experimentais, condicionados a ToA/energia/regulamentação.
- **Entre barcos:** uma sessão por rádio; troca bidirecional **half-duplex**, alternada em pequenos lotes, **um registro por pacote**, dados recentes primeiro; envio direto, sem inventário obrigatório; *best-effort*, sem retransmissão imediata obrigatória.
- **Durante sessões:** snapshot inicial dos registros; novos dados entram em sessões seguintes; tratamento de duplicatas assíncrono no datalogger. Reencontros reiniciam pelos mais recentes, com cooldown por vizinho depois de sessões concluídas.
- **Gateways:** têm prioridade, detectados também por janelas periódicas de escuta durante sessões barco–barco. Recebem todos os registros disponíveis no barco, inclusive de terceiros.
- **Retenção:** apenas **ACK autenticado após armazenamento durável no gateway** autoriza apagar o registro confirmado no barco; gateway sincroniza depois com servidor central em fila persistente.
- **Identidade e tempo:** registro = ID da embarcação de origem + contador persistente, com UTC do GPS como referência temporal.
- **Segurança de primeira versão:** PSK comum, handshake e chave de sessão para integridade/autenticidade de mensagens e proteção anti-replay; sem criptografia de conteúdo ou assinatura fim a fim.
- **Armazenamento em aberto:** TV Box com Linux/SQLite **ou** microSD. Não assumir que a Heltec guardará o histórico integral na RAM/flash interna.

## Escopo e documentação

Nesta fase, o desenvolvimento é da **comunicação LoRa/DTN no ESP32**. Integração de sensores, driver concreto de armazenamento, aplicação de gateway conectada à internet e interface de usuário ficam **fora do escopo imediato**, embora seus contratos sejam considerados na arquitetura.

- [Proposta Arquitetural v1.0](docs/PROPOSTA_ARQUITETURAL_V1.md) — apresentação para o orientador.
- [Arquitetura detalhada](docs/ARCHITECTURE.md).
- [Protocolo conceitual](docs/PROTOCOL.md).
- [Registro das decisões e pendências](docs/DECISIONS.md).
- [Estratégia de validação](docs/VALIDATION.md).
- [ESP-IDF e ferramentas](docs/TOOLING.md).
- [Análise do legado](docs/LEGACY_REVIEW.md).
- [Relatório de bancada RA-02 — 17/11/2026](docs/BENCH_RA02_RUN_2026-11-17.md).
- [Relatório de validação da Etapa 2A — 17/11/2026](docs/BENCH_RA02_STAGE2A_RUN_2026-11-17.md).
- [Relatório de validação da Etapa 2B.1 — 17/11/2026](docs/BENCH_RA02_STAGE2B1_RUN_2026-11-17.md).
- [Relatório de validação da Etapa 2B.2A — 17/11/2026](docs/BENCH_RA02_STAGE2B2A_RUN_2026-11-17.md).
- [Relatório de validação da Etapa 2B.2B — 17/11/2026](docs/BENCH_RA02_STAGE2B2B_RUN_2026-11-17.md).
- [Relatório de validação da Etapa 2B.2D — 17/11/2026](docs/BENCH_RA02_STAGE2B2D_RUN_2026-11-17.md).

## Referências

- [Protótipo anterior — tv-box_baniwa](https://github.com/danilo-uea/tv-box_baniwa): experiência de integração serial/SQLite, **não** protocolo DTN a portar.
- [Moreira et al., SBCUP 2026](https://sol.sbc.org.br/index.php/sbcup/article/view/43309): caracterização/otimização de parâmetros do enlace LoRa, não especificação de DTN.
- [Documentação oficial ESP-IDF](https://docs.espressif.com/projects/esp-idf/).

**Nota:** escolhas aprovadas nesta documentação foram discutidas para **proposta ao orientador**; não representam testes de campo, conformidade RF verificada ou decisão final de implementação.

## Enlace simulado (sem hardware)

`./tools/test_host.sh` executa testes unitários e integração A→B/B→A com falhas
determinísticas; `SANITIZE=1 ./tools/test_host.sh` usa ASan/UBSan. Os números
SIMULATED não são métricas de RF. O backend embarcado recusa TX; a FSM continua
LOCKED. [Arquitetura](docs/LINK_TRANSPORT.md), [relatório offline](docs/BENCH_OFFLINE_RUN_2026-11-17.md)
e [roteiro físico futuro](docs/FIRST_RF_PING_PROCEDURE.md).
