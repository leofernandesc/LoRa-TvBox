# Execução offline da Etapa 2B.2F — 17/11/2026

**Base:** `81760063ca870ca01f8bd047d374259c5bef8fd6` (`feature/ra02-esp32-bench`).
**Escopo:** integração do resultado do polling físico já existente com a API
de eventos do transporte, sem acessar rádio, serial, flash ou portas físicas.

## Verificações

| Verificação | Resultado |
|---|---|
| `bash tools/test_host.sh` | PASS, 12 grupos |
| Adaptador SX1278 RX + ingresso genérico | PASS em host |
| `ASAN_OPTIONS=detect_leaks=0 SANITIZE=1 bash tools/test_host.sh` | PASS, ASan/UBSan |
| LeakSanitizer | Não executável: erro de inicialização sob `ptrace` |
| Builds ESP-IDF NODE_A / NODE_B | Não executados: `idf.py` indisponível |
| Gravação e logs seriais nos ESP32 | Não executados |
| Recepção de pacote real/FIFO RX | Não testada |
| RF TX / configuração PA | Não executados; bloqueio preservado |

Os vetores nativos injetaram resultados RX do SX1278 em memória e verificaram
CRC, comprimento, versão, peer, duplicata/ordem, lacuna, RSSI/SNR, timeout,
falha e `TxDone` proibido. Não são medições RF ou provas de hardware.

## Próxima validação

Repetir testes e sanitizadores em ambiente sem restrições de LeakSanitizer;
compilar NODE_A/ID 1 e NODE_B/ID 2 com ESP-IDF v5.5.6 e auditar ELFs.
Somente então considerar janela RX nas placas; sem transmissor autorizado,
zero eventos continua sendo o resultado esperado. A validação física da FIFO
RX depende de um quadro realmente recebido, após encerramento do gate RF.

**Atualização posterior:** builds ESP-IDF e auditorias ELF dos dois nós
passaram em [CI](BENCH_RA02_STAGE2B2_FGH_CI_RUN_2026-11-17.md). Isto não altera
o fato histórico de que esta execução 2B.2F não compilou o IDF localmente,
não gravou as placas e não observou `RxDone` real.
