# Transporte de enlace experimental

`link_transport.h` define comandos (INIT/PREPARE/SEND/SAFE), eventos (DONE/RX/
TIMEOUT/ERROR) e resultados separados. Não conhece registradores, GPIO, SPI ou
características RF do SX1278. O codec e a FSM continuam em link_packet.

O backend `host_link.c` só compila sob LTV_BENCH_HOST_TX_SIM_ONLY; a combinação
com ESP_PLATFORM é rejeitada pelo header da FSM. Ele fica fora do CMake embarcado.
Não existe opção menuconfig para armá-lo. Um buffer de no máximo 43 bytes por
rádio representa um envio pendente; completar copia os bytes num evento limitado.
O teste controla perdas/duplicação/CRC; nenhuma aleatoriedade ou RF é usada.

O controlador host reutiliza bench_tx_plan/frame, bench_tx_fsm e link_tracker.
Não inicia sessão no init. Begin explícito libera apenas simulação. Step avança
relógio, prepara um PING e pede SEND somente no estado READY. Eventos DONE
avançam a FSM; timeout cancela sem retry. Abort é idempotente e SAFE cancela
operação pendente. Falha de backend é contabilizada e propagada.

O backend de produção desta interface é uma política restritiva: INIT/PREPARE/
SEND retornam UNSUPPORTED e SAFE não acessa hardware. O diagnóstico RX existente
em ra02_radio permanece independente. Não alegamos uma HAL completa para RX:
a futura ponte deverá traduzir eventos de ra02_radio_poll_frame para RX e usar
as métricas físicas já calculadas no driver. O SX1262 poderá traduzir seus
próprios eventos para o mesmo contrato sem mudar codec/FSM. Nenhuma ponte TX
física foi implementada. O preflight informativo não é parâmetro do transporte.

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
