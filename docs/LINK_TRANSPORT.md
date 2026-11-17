# Transporte de enlace experimental

`link_transport.h` define comandos (INIT/PREPARE/SEND/SAFE), eventos (DONE/RX/
TIMEOUT/ERROR) e resultados separados. Não conhece registradores, GPIO, SPI ou
características RF do SX1278. O codec e a FSM continuam em link_packet.

O backend `host_link.c` só compila sob LTV_BENCH_HOST_TX_SIM_ONLY; a combinação
com ESP_PLATFORM é rejeitada pelo header da FSM. Ele fica fora do CMake embarcado.
Não existe opção menuconfig para armá-lo. Um buffer de no máximo 43 bytes por
rádio representa um envio pendente; completar copia os bytes num evento limitado.
O teste controla perdas/duplicação/CRC; nenhuma aleatoriedade ou RF é usada.

Na 2B.2G, `ra02_tx_shadow.c` acrescenta outro backend **exclusivamente host**
para modelar estados SX1278 (FIFO, TxDone, mapeamento DIO0, standby, timeout e
falha de recuperação). Os valores de registradores só existem em variáveis:
nenhuma escrita SPI/PA ocorre. O arquivo é excluído do ESP-IDF e um `#error`
proíbe importá-lo na produção. [Contrato e limitações](BENCH_RA02_STAGE2B2G_TX_SHADOW.md).

O controlador host reutiliza bench_tx_plan/frame, bench_tx_fsm e link_tracker.
Não inicia sessão no init. Begin explícito libera apenas simulação. Step avança
relógio, prepara um PING e pede SEND somente no estado READY. Eventos DONE
avançam a FSM; timeout cancela sem retry. Abort é idempotente e SAFE cancela
operação pendente. Falha de backend é contabilizada e propagada.

O backend TX de produção continua sendo uma política restritiva: INIT/PREPARE/
SEND retornam UNSUPPORTED e SAFE não acessa hardware. Nenhuma ponte TX física
foi implementada. O preflight informativo não é parâmetro do transporte.

## 2B.2F — ponte somente RX

`ra02_rx_adapter.c` converte o resultado do polling `ra02_radio_poll_frame`
em `ltv_radio_event_t`, sem SPI/GPIO próprios e sem criar um comando de envio.
`rx_ingress.c` interpreta os eventos de RX através do mesmo `link_packet` e
`link_tracker` usados nos testes de integração; o firmware usa essa ponte na
janela RX de 10 segundos. A separação mantém o adaptador específico do SX1278
fora do codec genérico e deixa espaço para um futuro adaptador SX1262.

- `RxDone` sem CRC inválido: preserva bytes (até 43), tamanho, RSSI/SNR em q4 e
  `simulated=false`; decodifica e aplica whitelist de peer e sequência.
- FIFO de 44 a 64 bytes: propaga o comprimento sem copiar bytes/truncar; o
  ingresso classifica como quadro de enlace malformado por tamanho.
- CRC inválido, tamanho inválido do rádio e timeout viram eventos distintos,
  com contadores separados; `TxDone` não é aceito no caminho RX.
- Falha de polling registra `radio_error`, encerra a escuta e tenta retornar
  a standby. Após erro, o staging diagnóstico da FIFO TX é ignorado.
- Payload recebido nunca aparece nos logs; aceitação, peer, sequência e as
  métricas nominais continuam visíveis como antes.

O adaptador e o ingresso têm testes host com vetores determinísticos, inclusive
quadros longos, truncados, versão inválida, duplicata e sequência fora de ordem.
**Estes testes não exercitam a FIFO RX física nem demonstram recepção real.**
O backend `host_link.c` e sua simulação A↔B permanecem independentes deste
ingresso de produção. O bloqueio RF permanece inalterado.

O [dossiê 2B.2H](BENCH_RA02_STAGE2B2H_LAB_QUALIFICATION.md) documenta o
que deve ser medido/revisado antes do primeiro PING físico; nenhum gate foi
aprovado nesta entrega.

Limite experimental: sequência reinicia em 1 após reset explícito dos nós lógicos;
não é identidade DTN persistente nem proteção anti-replay. O tracker preservado
rejeita sequências antigas; reset de ambos é necessário para novo ensaio isolado.

## Métricas de simulação

Reproduzir: `./tools/test_host.sh`; sanitizadores: `SANITIZE=1 ./tools/test_host.sh`.
A suíte imprime SIMULATED por cenário, com planned, sent, delivered, valid,
duplicate_or_old, CRC, malformed, missing, timeout, abort e backend_errors.
`sent` é SEND aceito pelo mock, não transmissão física. `delivered` conta eventos
RX, incluindo cópias injetadas (pode exceder sent). `valid/sent` é a razão de
quadros únicos aceitos por solicitações aceitas; denominador zero é indefinido.
As amostras de corrupção são repetições deliberadas do mesmo quadro e não
constituem estimativa de confiabilidade de canal. `missing` é o contador histórico
de lacunas entre sequências observadas; um quadro atrasado não desfaz a lacuna.
RSSI=-100 dBm e SNR=7 dB no evento são constantes SIMULATED, não medidas.

Nominais A→B e B→A: 3 planejados, 3 enviados simulados, 3 entregues, 3 válidos.
Falhas determinísticas: perda, duplicação, fora de ordem, CRC, truncamento,
comprimento acima do buffer, versão desconhecida, peer inesperado, falta de
TxDone/deadline, evento DONE em LOCKED/terminal, aborto pendente/idempotente,
falhas de init/send/SAFE e ausência de autorização host. Reset experimental
recomeça a sequência e tracker explicitamente. Todos são testes software.
