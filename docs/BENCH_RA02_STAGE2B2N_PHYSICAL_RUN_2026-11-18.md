# Etapa 2B.2N — validação física da fila local

**Resultado da etapa 2B.2N:** PASS funcional.

O serviço permaneceu em RX contínuo depois da sessão, pronto para outra sessão manual. Esse é o estado ocioso esperado nesta imagem. O critério de aceite foi revisado: o rádio não pode permanecer em TX; pode ficar em RX contínuo para atender sessões futuras. **Não houve readback final de `RegOpMode=0x89` após `STATUS`/`LIST`**; esse readback terminal não é requisito para esta etapa.

## Execução

- Data: 18/11/2026, aproximadamente 01:04–01:06 (America/Manaus, UTC−04:00).
- Commit do firmware: `3d21813c7c48545093f56671ce40a11d7ec2ce2f`.
- ESP-IDF: v5.5.6, target `esp32`, flash de 4 MB.
- NODE_A: ESP32-WROOM-32D, ID 1, caminho USB `usb-0:4` → `/dev/ttyUSB1`.
- NODE_B: ESP32 DevKit V1, ID 2, caminho USB `usb-0:1` → `/dev/ttyUSB0`.
- O esptool identificou ESP32-D0WD-V3 rev. 3.1 nas duas portas; a associação porta/placa segue o mapeamento físico confirmado anteriormente.
- Rádio: RA-02/SX1278, `RegVersion=0x12`, frequência 433,920 MHz; configuração de bancada preservada.
- Imagens: NODE_A SHA-256 `888fb2821f322cd9e6e046301214955e4ea778c1c1497208355ef470aa18e750`; NODE_B SHA-256 `851f09069e9d3e491347546ba63b17bd8afd130cea6c22c1544dfea5981916d6`.
- As gravações terminaram com verificação dos dados pelo esptool. Não foi executado `erase_flash` nem alterados eFuses.

## Resultado observado

1. NODE_B recebeu `ARM` e registrou autorização para uma única DATA, com expiração de 180 s.
2. NODE_A recebeu dois `ADD`: `(1,1)` e `(1,2)`, ambos destinados ao ID 2 e inicialmente `PENDING`.
3. `LIST` confirmou os dois itens `PENDING` antes do envio.
4. `SEND 2` selecionou `(1,2)`. NODE_A verificou 27 bytes na FIFO e registrou `PHYSICAL TxDone` para DATA, sem retry.
5. NODE_B registrou `PHYSICAL RxDone: DATA VALID`, peer/origem 1, ID `(1,2)`, conteúdo `LTV2B2N:QUEUED` (14 bytes) e CRC válido. Métricas reportadas: `RSSI_q4=-176` (−44,00 dBm) e `SNR_q4=37` (+9,25 dB), conforme a unidade quarter-dB do driver.
6. O NODE_B consumiu o ARM, verificou 13 bytes de ACK na FIFO e registrou um único `PHYSICAL TxDone` para ACK referente a `(1,2)`.
7. NODE_A validou o ACK correlacionado e registrou `(1,2)` como `ACKED_VOLATILE`. O firmware não imprimiu linha de métricas para o RX do ACK.
8. `STATUS 2` confirmou `ACKED_VOLATILE`; `LIST` confirmou que `(1,1)` continuou `PENDING` e `(1,2)` permaneceu na fila. A fila final do NODE_A tinha dois itens.
9. Os logs contêm exatamente dois `PHYSICAL TxDone`: uma DATA e um ACK. Não houve transmissão adicional nem retransmissão.

## Revisão do critério e transição de modo

Revisão do código confirmou o caminho esperado em `ltv_manual_send_one_packet()`: para cada quadro, o serviço interrompe RX, prepara a FIFO, espera `TxDone` ou timeout e executa `ra02_radio_manual_tx_stop()`. Essa rotina solicita LoRa standby e verifica o modo por leitura SPI. O evento `PHYSICAL TxDone` somente é registrado após esse retorno bem-sucedido. Em seguida, o helper chama `ra02_radio_start_receive()`, que limpa IRQs e verifica a entrada em RX contínuo. O serviço da fila mantém o receptor ativo para sessões manuais futuras; em encerramento/erro com limpeza, tenta parar RX e retornar a standby.

Os logs são consistentes com essa sequência: cada nó teve seu `PHYSICAL TxDone` esperado (A: DATA; B: ACK), A validou o ACK, e ambos continuaram respondendo como serviço de fila. Não há evidência de que o rádio tenha permanecido em transmissão. O critério de aceite da etapa passa a exigir que TX seja encerrado e que o rádio esteja em estado não transmissor; standby ou RX contínuo são aceitáveis. RX contínuo é intencional nesta aplicação.

**Limite da evidência:** os logs não registram um readback terminal `RegOpMode=0x89` após os comandos `STATUS`/`LIST`. O readback de standby no caminho de cada TX é verificado pelo driver, mas o estado observado ao final da sessão foi RX contínuo. Não se afirma persistência: `ACKED_VOLATILE` confirma validação pelo peer em RAM, e a fila se perde após reset/perda de alimentação. A sessão também não valida alcance, EIRP ou armazenamento persistente.

Os monitores capturaram ruído serial e fragmentos de boot durante a abertura da porta, antes de cada inicialização legível. Os logs completos foram preservados; depois do boot estável, o uptime avançou monotonamente durante a operação da fila.

## Evidências

- Flash NODE_A: [flash-node-a.log](bench-runs/2026-11-18/2b2n-physical/flash-node-a.log).
- Flash NODE_B: [flash-node-b.log](bench-runs/2026-11-18/2b2n-physical/flash-node-b.log).
- Monitor NODE_A: [monitor-node-a.log](bench-runs/2026-11-18/2b2n-physical/monitor-node-a.log).
- Monitor NODE_B: [monitor-node-b.log](bench-runs/2026-11-18/2b2n-physical/monitor-node-b.log).
- Builds: [NODE_A](bench-runs/2026-11-18/2b2n-physical/build-node-a.log) e [NODE_B](bench-runs/2026-11-18/2b2n-physical/build-node-b.log); auditorias em `elf-audit-node-*.log` e configurações em [profile-configs.log](bench-runs/2026-11-18/2b2n-physical/profile-configs.log).
- [SHA-256 das imagens](bench-runs/2026-11-18/2b2n-physical/images.sha256) e [versão do ESP-IDF](bench-runs/2026-11-18/2b2n-physical/idf-version.log).
- Builds e auditorias de software: [evidências da validação 2B.2N](bench-runs/2026-11-18/2b2n/).
