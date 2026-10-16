# Planejamento de validação — LoRa-TvBox v1.0

**Estado:** plano de testes, não relatório de resultados. Baseado na [Proposta Arquitetural v1.0](PROPOSTA_ARQUITETURAL_V1.md). Nenhum desempenho foi medido ou homologado nesta etapa.

## 1. Cenários funcionais

| Caso | Situação | Resultado esperado |
|---|---|---|
| T01 | A e B geram registros de origens distintas | Trocam diretamente registros dos mais recentes para os mais antigos, em lotes alternados |
| T02 | B recebe repetidamente o mesmo `record_id` | Recepção não bloqueia rádio por busca no histórico; deduplicação assíncrona mantém uma cópia lógica |
| T03 | Um pacote entre A e B é perdido | Não há retransmissão imediata obrigatória; o emissor conserva o registro |
| T04 | Contato A–B cai após poucos pacotes | Progresso parcial é válido; nenhum registro local é apagado pelo encontro |
| T05 | A transmite dados a B; B encontra C; C encontra gateway | Gateway recebe registro com **origem A**, não C |
| T06 | Vários registros surgem durante encontro A–B | São armazenados, mas **não entram** no snapshot da sessão em andamento |
| T07 | A e B se reencontram depois | Cada um recomeça pelos mais recentes; não utiliza cursor anterior |
| T08 | Dois barcos navegam juntos e completam sessão | Cooldown evita abrir imediatamente outra sessão idêntica com o mesmo vizinho |
| T09 | Dois beacons colidem ou negociações começam simultaneamente | Backoff/desempate permite nova tentativa sem sessão concorrente |
| T10 | Três ou mais barcos audíveis | No máximo uma sessão ativa por SX1262; registrar oportunidades perdidas |
| T11 | Barco em sessão detecta gateway numa janela periódica | Encerramento seguro entre pacotes; prioridade para gateway autenticado |
| T12 | Beacons a 10±2 s e 5±1 s | Medir tempo de descoberta, colisões, ocupação RF e impacto energético; nenhuma latência garantida |
| T13 | Contatos de duração curta/longa e trajetórias diferentes | Medir registros úteis e idade dos dados, sem assumir tempo mínimo |
| T14 | Dois registros têm valores iguais ou mesmo timestamp | `record_id` diferencia amostras distintas |
| T15 | Reinício depois de gerar registros | Sequência persistente não repete IDs |
| T16 | GPS perde referência temporal | Usar tempo estimado com indicador; não falsificar horário confiável |
| T17 | Buffer RX enche ou datalogger demora/falha | Comportamento observável e seguro; não afirmar persistência só por estar na RAM |
| T18 | Gateway recebe dados próprios e de terceiros do barco | Confirma exatamente o conjunto persistido e preserva origens |
| T19 | Barco recebe ACK autenticado de gateway para parte do acervo | Apaga **apenas IDs confirmados**; mantém pendentes |
| T20 | Gateway falha antes de commit | Não emite ACK de persistência; barco mantém registro |
| T21 | ACK de gateway se perde | Barco reenvia; gateway deduplica sem duplicação lógica |
| T22 | Internet do gateway cai durante upload LoRa | Gateway só confirma se possuir armazenamento local durável e fila recuperável |
| T23 | Gateway reinicia após ACK ao barco e antes de sincronizar nuvem | Dados persistem e a fila de internet retoma até servidor central confirmar |
| T24 | Dois gateways recebem o mesmo registro | Servidor central deduplica por `record_id` e conserva a origem correta |
| T25 | Terceiro sem PSK tenta sessão | Handshake rejeita acesso à sessão autenticada |
| T26 | Mensagem/ACK de gateway forjado ou antigo é repetido | Integridade/autenticação de sessão e anti-replay impedem exclusão indevida |
| T27 | Nó autorizado falsifica o ID de outro nó | Registrar limitação inerente à PSK comum; **não afirmar identidade individual forte** |
| T28 | Registro não cabe no payload LoRa após metadados e MAC | Projeto detecta necessidade de esquema compacto/fragmentação antes da implementação |
| T29 | Lotes muito grandes ou perfil SF lento | Medir custo e reduzir tamanhos/intervalos sem comprometer a regulamentação |

## 2. Métricas recomendadas

- **Encontro:** duração observada, tempo de descoberta, tempo até primeiro registro útil, registros únicos e duplicados, idade dos registros efetivamente disseminados, taxa de entrega ao gateway.
- **Rádio:** RSSI, SNR, PDR por frame, CRC inválido, colisões, retransmissões (principalmente gateway), tempo no ar (ToA), ocupação do canal.
- **Recursos:** uso de RAM/PSRAM, tamanho/pico do buffer, taxa de gravação do datalogger, energia por registro útil e autonomia estimada/medida.
- **Confiabilidade:** ACKs válidos, confirmações perdidas, recuperação após reinício, registros pendentes, percentual de ingestão central.

**Não confundir** PDR físico, porcentagem de registros replicados entre barcos e taxa de descarregamento no gateway: são métricas diferentes.

## 3. Etapas de teste sugeridas

1. **Simulação de protocolo**, registros e armazenamento mockado: perdas, interrupções, idempotência, snapshots, turnos e handshakes.
2. **Bancada com duas Heltec V4:** descoberta, beacon/jitter, autenticação, envio direto em lotes e RX assíncrono.
3. **Três embarcações simuladas e gateway:** replicação em cadeia, preferência por gateway, ACK e exclusões seguras.
4. **Ensaios de armazenamento e energia:** TV Box Linux/SQLite versus microSD quando o orientador decidir como prosseguir; confirmar consumo, latência e recuperação.
5. **Campo nos rios ou cenários móveis equivalentes:** durações observadas, alcance, colisão, orientação de antena, clima/obstruções e autonomia.
6. **Backend central em fase posterior:** fila durável no gateway e consolidação por internet.

## 4. Limites e referências

Os beacons nominais de **10 s ±2 s** para barcos e **5 s ±1 s** para gateways são hipóteses experimentais, sujeitas a ajuste por ToA e requisitos RF brasileiros. Parâmetros de SF/BW/CR/potência, tipos de dados e taxas de geração ainda não foram selecionados.

O trabalho de [Moreira et al. (SBCUP 2026)](https://sol.sbc.org.br/index.php/sbcup/article/view/43309) aborda adaptação de parâmetros LoRa em outros cenários; **não valida** o protocolo DTN proposto. Inventários versus envio direto poderão constituir futura comparação experimental, mas **não** são requisito do baseline.
