# Etapa 2B.2D — FSM TX offline com simulação exclusivamente em testes host

**Branch:** `feature/ra02-esp32-bench`  
**Base confirmada:** Etapa 2B.2C, NODE_A e NODE_B com FIFO TX de 15 bytes escrita/verificada por SPI, LoRa standby `0x89`, sem RF.  
**Situação:** validada em 17/11/2026 nos testes host e nos dois ESP32; consulte o [relatório da execução](BENCH_RA02_STAGE2B2D_RUN_2026-11-17.md) e os [logs seriais](bench-runs/2026-11-17/). **A FSM do firmware permanece LOCKED e não existe função para emitir RF.**

## Motivação e escopo

Antes de integrar `RegOpMode=TX`, `RegPaConfig` e a IRQ física `TxDone`, testamos de forma independente a política de uma sessão de PINGs. O componente `bench_tx_fsm.[ch]` depende só do `bench_tx_plan`, sem chamadas ESP-IDF, SPI ou bibliotecas de rádio.

Estados possíveis: `LOCKED`, `READY`, `WAIT_DONE`, `GAP`, `COMPLETE`, `TIMEOUT`, `ABORTED`. A FSM não faz envio; ela só recebe eventos.

Uma sessão experimental nominal teria três quadros PING de 15 bytes, intervalo mínimo de 2 s após o evento TxDone e timeout de 500 ms para cada TxDone. Sem evento dentro desse prazo, vai para TIMEOUT e **não tenta retransmitir**. Após o limite de quadros, vai para COMPLETE. Abortos impedem novas ações. O relógio usa `uint32_t` com comparação segura para wrap, assumindo intervalos inferiores a 2^31 ms.

## Bloqueio explícito no firmware

- `ltv_bench_tx_fsm_init()` copia um plano válido e sempre inicia `LOCKED`.
- Somente se `LTV_BENCH_HOST_TX_SIM_ONLY` for definido, o código exporta `ltv_bench_tx_fsm_sim_begin()` e `ltv_bench_tx_fsm_sim_issue()`.
- O `main/app_main.c` **não** define essa macro; apenas inicializa a FSM, verifica LOCKED e registra `TX FSM LOCKED (NO RF): planned=3 issued=0 completed=0`.
- Se `ESP_PLATFORM` e `LTV_BENCH_HOST_TX_SIM_ONLY` aparecerem juntos, a compilação falha via `#error`. A verificação de objeto GCC sem macro comprovou localmente a ausência dos símbolos `sim_begin`/`sim_issue`.
- Nem a aplicação nem a FSM escrevem `RegOpMode=0x8B`, `RegPaConfig` ou PA DAC. Não há timer para emissão real, nem comando de TX no boot.
- O caminho RX e o staging da FIFO da etapa 2B.2C permanecem inalterados, salvo log e integração da FSM bloqueada.

## Testes de software nesta entrega

- O novo teste nativo `test_bench_tx_fsm.c` passou com GCC + AddressSanitizer + UndefinedBehaviorSanitizer. Foram exercitados rejeição de planos inválidos, LOCKED inicial, sequência de três PINGs simulados, espaçamento mínimo, TxDone adiantado/fora de estado, timeout, ausência de retry, aborto e wrap de millis.
- A compilação de `bench_tx_fsm.c` sem a macro de simulação também passou no GCC com `-Werror`, e `nm` confirmou ausência dos símbolos de simulação.
- Os seis testes anteriores passaram no Codex na etapa 2B.2C; `./tools/test_host.sh` agora contém **sete grupos**, que devem ser executados integralmente no Ubuntu.
- **Ainda não executados:** compilação ESP-IDF desta revisão, gravação, IRQ física TxDone, PA, TX RF, enlace e recepção real de payload.

## Critérios para o Codex

1. Atualizar `feature/ra02-esp32-bench` sem sobrescrever `.config/` ou stashes; não alterar `main`.
2. Ativar ESP-IDF v5.5.6 (`esp32`, flash 4 MB), executar `./tools/test_host.sh` (sete grupos PASS).
3. Compilar NODE_A/ID 1 e NODE_B/ID 2 em diretórios e `sdkconfig` separados.
4. Com `gcc -c` sem `-DLTV_BENCH_HOST_TX_SIM_ONLY`, usar `nm` para confirmar que `ltv_bench_tx_fsm_sim_begin` e `ltv_bench_tx_fsm_sim_issue` não estão disponíveis. Inspecionar ELF embarcado, se necessário.
5. Verificar por código que não há `RegOpMode=0x8B` nem escrita PA; manter as duas antenas originais com montagem estável.
6. Se os builds e auditoria passarem, identificar as portas USB físicas e gravar o firmware que permanece RF-off nos dois ESP32.
7. Nos logs, buscar `TX FSM LOCKED (NO RF)`, `TX LOCKED (DRY RUN)`, `RF TX DISABLED`, `RegVersion=0x12`, standby `0x89`, RX `0x8D`, staging FIFO readback PASS e retorno a standby.
8. Publicar relatório/logs num único commit na branch. Não habilitar RF ou alegar que TxDone físico ocorreu.

## Pré-requisito para qualquer transmissão real

A [revisão RF](BENCH_RA02_STAGE2B2_RF_GATE.md) continua pendente. Conforme item 4.1.5 do [Ato Anatel 14.448/2017](https://informacoes.anatel.gov.br/legislacao/atos-de-requisitos-tecnicos-de-gestao-do-espectro/2017/1139-ato-14448), 433–435 MHz tem limite 10 mW EIRP e requisitos adicionais de emissões; a montagem experimental ainda precisa de confirmação de enquadramento, ganho/perdas, potência conduzida, alimentação e condições de ensaio.

A futura integração de um driver físico TX deverá incorporar o gate RF e nunca utilizar uma permissão de simulação host para emitir sinais. Não atribuir sucesso de RF a eventos TxDone simulados.

Referência técnica: [Semtech SX1276/77/78/79 datasheet](https://media.digikey.com/pdf/Data%20Sheets/Semtech%20PDFs/SX1276-79_DS_Rev3.PDF).
