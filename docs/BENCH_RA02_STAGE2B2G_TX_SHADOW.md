# Etapa 2B.2G — modelo de sequência TX SX1278, somente host

**Base:** 2B.2F (`ec457b1773f456320e68a30d8d23a8981d297d0c`).
**Escopo:** preparar e testar o contrato para a futura integração TX sem
implementar modo TX físico, PA, transmissão ou caminho de arming embarcado.

## Modelo de rádio sem hardware

`ra02_tx_shadow.[ch]` modela registradores/IRQ e a FIFO para a interface
`ltv_radio_port_t`. Apenas a simulação host pode importar o header: o código
rejeita builds sem `LTV_BENCH_HOST_TX_SIM_ONLY` ou com `ESP_PLATFORM` e não
faz parte de nenhum `idf_component_register`.

- INIT parte de standby LoRa (`0x89`) com mapeamento DIO0=RxDone.
- PREPARE aceita 11–43 bytes e armazena uma cópia limitada em memória.
- SEND *simulado* descarta TxDone antigo, modela DIO0=TxDone e `0x8B`, sem
  chamadas SPI/GPIO nem qualquer byte de RegPaConfig/RegPaDac.
- IRQ com TxDone confirma standby e restaura mapeamento de RX antes de produzir
  evento DONE com `simulated=true` para a FSM existente.
- Ausência de TxDone não conclui envio; timeout leva SAFE, sem retry.
- Falha de SAFE ou de confirmação de standby permanece explicitamente falha;
  não se declara rádio seguro, e o modelo recusa outra emissão pendente.

O teste de integração usa a FSM host já existente e cobre sucesso, TxDone
obsoleto, falta de TxDone, falha de staging,
timeout sem retry, aborto e falhas de retorno ao estado seguro. O software
embarcado permanece com backend TX `UNSUPPORTED`, FSM `LOCKED` e preflight
`BLOCKED`; nenhum passo host consegue armar o ESP32.

## Resultado e limite de evidência

`bash tools/test_host.sh`: **13 grupos PASS** (12 anteriores + sombra TX).
`ASAN_OPTIONS=detect_leaks=0 SANITIZE=1 bash tools/test_host.sh`:
**PASS, 13 grupos**, ASan/UBSan. O executor não suporta inicialização do LeakSanitizer
sob `ptrace`. ESP-IDF não estava disponível para novos builds neste executor.

**Não implementado:** driver TX físico, registro PA, autorização RF,
instrumentação, TxDone real, medição de potência e enlace em placa.

**Atualização posterior:** o firmware contendo esta etapa passou nos builds
NODE_A/NODE_B e na [auditoria ELF no GitHub Actions](BENCH_RA02_STAGE2B2_FGH_CI_RUN_2026-11-17.md),
sem exportar símbolos `ra02_tx_shadow_` em produção.

Para converter o modelo em implementação, é necessária uma revisão separada
de datasheet, módulo físico, caminho PA, power budget, evidencia regulatória,
testes com hardware seguro e autorização expressa. O modelo não equivale a
essa revisão nem é código apropriado para transmitir.
