# Etapa 2B.2F — integração do RX físico ao transporte (sem RF TX)

**Branch:** `feature/ra02-esp32-bench`  
**Referência anterior:** `81760063ca870ca01f8bd047d374259c5bef8fd6`  
**Status:** implementação da ponte e testes nativos; build/flash em placa e
recepção de pacote real não são declarados como executados nesta entrega.

## Escopo implementado

1. Preservado o driver `ra02_radio_poll_frame` (IRQ, FIFO e métricas) que já
   possuía validação de janela RX sem pacote nos dois ESP32.
2. Adicionado `ra02_rx_translate`, adaptador puro `ra02_rx_kind_t` →
   `ltv_radio_event_t`, sem chamada a SPI, GPIO, TX ou PA.
3. Adicionado `ltv_link_rx_ingest`, ingresso genérico que decodifica o quadro,
   registra CRC/erros/tamanho/peer/timeouts e atualiza o tracker experimental.
4. Ligado o loop RX do `app_main.c` à ponte, preservando mensagens de
   diagnóstico, janela de dez segundos e retorno a standby. Erros interrompem
   a janela; o staging da FIFO TX só ocorre depois de parada bem-sucedida e
   sem erro anterior de RX.
5. O componente `link_transport` agora compila o ingresso RX em firmware,
   mas o backend host-only TX continua excluído. O backend TX de produção
   permanece `UNSUPPORTED`; a FSM continua `LOCKED`.

## Tamanho e semântica dos eventos

O driver admite FIFO RX de 1 a 64 bytes, mas o protocolo de PING experimental
admite de 11 a 43 bytes. O adaptador nunca faz truncamento silencioso: 44–64
bytes transportam apenas o comprimento e são rejeitados antes de decodificar.
Uma falha física de tamanho (`RA02_RX_BAD_LENGTH`) mantém contador próprio.
Para um `RxDone` com CRC inválido, o adaptador não copia payload. Para quadros
aceitos, RSSI/SNR continuam estimativas q4 do SX1278, **não são calibração RF**.

Os contadores de sequências antigas/duplicadas e lacunas permanecem históricos;
não há persistência, ACK, autenticação ou protocolo DTN nesta etapa.

## Verificação nativa nesta entrega

- `bash tools/test_host.sh`: **PASS, 12 grupos** (11 anteriores + ponte RX).
- `ASAN_OPTIONS=detect_leaks=0 SANITIZE=1 bash tools/test_host.sh`:
  **PASS**, AddressSanitizer e UndefinedBehaviorSanitizer. O LeakSanitizer não
  conseguiu inicializar sob o `ptrace` deste executor; sua detecção foi
  desativada apenas nessa execução. Não declarar verificação de vazamentos.
- ESP-IDF `idf.py` não disponível neste executor, portanto **sem build ESP32**,
  gravação, captura serial ou recepção física nesta execução.

## Critérios para bancada

- `./tools/test_host.sh` e `SANITIZE=1 ./tools/test_host.sh` devem passar,
  incluindo o grupo `test_ra02_link_rx_bridge.c`.
- Builds separados para NODE_A/ID 1 e NODE_B/ID 2, ESP-IDF v5.5.6 target
  esp32, flash 4 MB, sem macro `LTV_BENCH_HOST_TX_SIM_ONLY`.
- Auditoria dos ELFs: sem símbolos de simulação, comando de modo TX,
  configuração de potência PA ou emissor RF.
- Monitor em placa: `RF PREFLIGHT BLOCKED`, `TX FSM LOCKED`, RX contínuo e
  posterior standby; sem transmissor, zero RX é esperado.
- Recepção real só pode ser declarada validada após um `RxDone` com quadro
  físico efetivamente recebido, acompanhado dos logs e critérios do gate RF.

**Proibido nesta etapa:** autorizar TX, habilitar potência PA, executar PING
real, inferir recepção de testes sintéticos ou alterar a branch `main`.
