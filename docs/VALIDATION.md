# Estratégia de validação — planejamento, sem implementação

## Objetivo

Verificar que o protocolo atende à comunicação oportunista do projeto e produzir resultados reprodutíveis de confiabilidade, eficiência e custo de comunicação. Não declarar desempenho a partir de hipóteses.

## 1. Testes funcionais (especificação de cenários)

| Caso | Experimento | Resultado esperado |
|---|---|---|
| T01 | A e B começam com dados disjuntos | Cada um adquire dados ausentes do outro durante contato suficiente |
| T02 | A e B compartilham alguns IDs | Duplicatas não são regravadas; só diferenças são solicitadas |
| T03 | B desaparece no meio de uma transferência | Cópias confirmadas permanecem; dados não confirmados podem ser reofertados |
| T04 | A e B se reencontram após interrupção | Sincronização avança sem perda ou duplicação lógica |
| T05 | A transfere a B, B encontra C, C encontra gateway | Registros originados em A chegam ao gateway sem contato direto A↔gateway |
| T06 | Gateway reinicia antes do commit de um DATA | Barco não considera aquele registro confirmado |
| T07 | ACK de DATA se perde | Retransmissão é idempotente; uma cópia lógica no destino |
| T08 | Dois barcos anunciam simultaneamente | Backoff/arbitragem permitem eventual sessão |
| T09 | Três barcos se encontram | Nenhum transmitindo causa corrupção; sessão única por transceptor no MVP |
| T10 | Dois registros têm mesma leitura/mesma hora | Record IDs distinguem amostras legítimas |
| T11 | Reinício do ESP32 no meio de sessão | Não aparecem IDs repetidos; protocolo retoma por nova sessão |
| T12 | Inventário excede tamanho de frame | Paginação e validação evitam truncamento ou perda silenciosa |
| T13 | Um nó só possui dados muito recentes | Política prioriza recentes sem impedir progresso dos antigos |
| T14 | Versão de protocolo incompatível | Encontro é rejeitado sem desserialização insegura |
| T15 | Gateway já possui parte do acervo | Upload transmite apenas registros em falta |
| T16 | Storage simulado responde FULL / TIMEOUT | Não ocorre ACK de persistência; sinaliza falha |
| T17 | Captured_at inválido ou relógios desalinhados | Ordem é determinística e não reescreve timestamps originais |
| T18 | Barcos passam em sentidos opostos, com contato simulado muito curto e interrupção súbita | A sessão produz progresso útil desde o início, preferencialmente entregando registros recentes |
| T19 | Vários registros recebidos de A são transportados por B ao gateway fixo | O gateway armazena com `origin_node_id = A`, não atribui coleta a B, e evita duplicatas |
| T20 | Barcos com origens diferentes e timestamps intercalados | Priorização global por recência, não por identidade do barco; ordem nos dois sentidos é verificável |
| T21 | Inventários muito grandes e contato encerrado antes do fim da enumeração | Algum registro recente é entregue antes que o histórico completo seja listado, se o enlace durar o suficiente para a troca mínima |
| T22 | Movimento paralelo, cruzamento e aproximação oposta com vários perfis de duração | Protocolo não requer duração conhecida; resultados são relatados por duração observada e qualidade do canal |
| T23 | Barco alcança gateway fixo levando registros de diversas origens | Objetivo de descarregar **todo o acervo**: cada origem preservada; marcar completo apenas com todas as confirmações |
| T24 | Contato com gateway cai antes do fim da descarga | Registros já confirmados podem ser excluídos com segurança, pendentes permanecem; descarregamento é parcial e continua no próximo contato, sem atribuição incorreta de origem |
| T25 | Barco entrega dados próprios e de terceiros; gateway responde ACK de persistência individual | Exclui **somente** os registros cujos IDs foram efetivamente confirmados pelo gateway; preserva os demais |
| T26 | ACK de gateway se perde e barco reenvia registro | Gateway deduplica e confirma, sem duplicação lógica nem perda local |
| T27 | Gateway falha antes de persistir o dado | Nenhum ACK de persistência válido; barco não apaga o registro |
| T28 | Barco reinicia após receber ACK e antes de concluir limpeza local | Recuperação não apaga registros não confirmados; retransmissão idempotente aceitável |
| T29 | Barco apaga registro confirmado, depois recebe novamente o mesmo ID de outro barco | Avaliar retenção mínima de recibos/tombstones para evitar circulação e retransmissões desnecessárias |
| T30 | Dois gateways terrestres recebem registros iguais por barcos diferentes | Após sincronização pela internet, a base compartilhada registra uma única cópia lógica por `record_id` e preserva origem do barco |
| T31 | Gateway perde conexão de internet durante contato LoRa | Se houver armazenamento local durável, confirma ao barco após commit e mantém fila; se não puder garantir persistência/encaminhamento, não autoriza exclusão |
| T32 | Gateway reinicia após ACK LoRa e antes de enviar à nuvem | Fila persistente é retomada sem perder os registros já confirmados ao barco |
| T33 | Confirmação da nuvem se perde após ingestão de registro | Gateway reenvia de forma segura; servidor central deduplica por `record_id` |
| T34 | Dois gateways fisicamente distantes e conectados somente via internet | Compartilham acervo sem comunicação LoRa entre gateways; topologia concreta aguarda decisão |

## 2. Métricas

**Aplicação:** número de registros novos coletados por encontro, fração da união obtida, dados transferidos por direção, **idade dos registros efetivamente transferidos**, latência de convergência, proporção de histórico antigo entregue, duplicações evitadas, bytes e minutos por registro útil, porcentagem recuperada pelo gateway e **proporção de origem preservada corretamente**.

**Rádio:** RSSI, SNR, PDR, número de retransmissões, colisões/CRC inválido, ToA por tipo de frame, ocupação de RX/TX, sucessos de descoberta, duração de sessão, alcance, número de encontros perdidos.

**Recursos:** RAM e flash disponíveis, CPU ocupada, energia por registro útil (medida instrumentalmente quando houver recursos), variação com duty cycle e SF/BW/TP.

Definir os denominadores: PDR de frames RF ≠ taxa de conclusão de registros ≠ taxa de dados coletados pelo gateway.

## 3. Fases propostas

1. **Simulação do protocolo sem rádio:** duas ou mais instâncias de estado; perdas, interrupções, duplicatas, registros concorrentes e armazenamento falho.
2. **Bancada com dois ESP32 + rádio:** HELLO, sessão, inventário paginado, troca bidirecional e logs.
3. **Três ESP32 e um gateway:** contatos A–B, B–C, C–G; falhas e retomada; teste de contenda. A sincronização dos gateways pela internet será validada **em fase posterior**, quando seu backend for definido.
4. **Campo (barcos ou equivalente móvel):** observar e registrar as durações **realizadas** dos contatos, não presumir sua duração antecipadamente; avaliar cenários de deslocamento oposto/paralelo/transversal, antena, distância, obstrução, taxa de aquisição e vazão útil.
5. **Comparativos para eventual artigo:** estratégia com inventário versus flooding ingênuo; FIFO versus prioridade recente; janela fixa versus adaptação; medir em condições equivalentes.

## 4. Critérios de aceite preliminares

Nenhum registro persistido deve desaparecer devido a um ACK entre barcos; **somente registros confirmados de forma durável pelo gateway podem ser excluídos localmente**; reinícios/retentativas não criam duplicata lógica; uploads só são marcados depois de confirmação do gateway; sessões incompletas ainda entregam progresso verificável; ambas as direções são atendidas. Metas numéricas serão definidas após caracterizar tráfego e duração dos contatos.

## 5. Literatura fornecida

Moreira et al., SBCUP 2026 (*LoRaBB*) exploram SF, BW, potência, RSSI, SNR, PDR e eficiência. Nos cenários simulados reportam ganho médio de 27,6% em PDR frente a ADR, até 54,2% menos energia por pacote e 78,1% menos colisões; na validação prática, redução de 16,20% do ToA. Esses resultados **não são previsões de desempenho do presente sistema**, pois ambiente, protocolo e topologia diferem. É referência para avaliação de PHY, não desenho completo de DTN.

Referência: https://sol.sbc.org.br/index.php/sbcup/article/view/43309
