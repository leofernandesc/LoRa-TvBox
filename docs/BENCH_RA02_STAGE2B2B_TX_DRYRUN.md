# Etapa 2B.2B — planejamento de PING e tempo no ar (sem transmissão)

**Branch:** `feature/ra02-esp32-bench`. Base validada: Etapa 2B.2A no WROOM/NODE_A e DevKit/NODE_B. **Não há função de TX no rádio nem comandos de emissão nesta entrega.**

## O que foi implementado

- `components/link_packet/bench_tx_plan.[ch]`: construção determinística, **somente em memória**, de PINGs experimentais no formato existente `link_packet`.
- Apenas identidades de bancada `1` e `2`; de **1 a 5 quadros** e intervalo de **2 a 60 segundos**. O plano sugerido para eventual ensaio, ainda não autorizado, é **3 quadros**, 2 segundos entre eles.
- Payload fixo `PING` (4 bytes). Quadro total: **15 bytes**. Sequência 1..N, big-endian, sem ACK, retry ou envio automático.
- Estimativa determinística de tempo no ar para SF7, BW125, CR4/5, CRC físico ligado, cabeçalho explícito, preâmbulo de 8 símbolos e DE desabilitado: **46.336 µs por PING de 15 bytes**; **139.008 µs acumulados** em três quadros. A estimativa não é medição nem garante conformidade de EIRP, ocupação de canal ou emissões espúrias.
- `main/app_main.c` imprime `TX LOCKED (DRY RUN)` e os parâmetros calculados; continua a **janela de RX de 10 segundos** da Etapa 2B.2A sem alterações de modo TX, PA ou FIFO TX.
- Testes host de vetores binários, cálculo de airtime, contadores, limites de comprimento e rejeições, incluindo valores adulterados do plano.

## Ponto de segurança

A capacidade de **serializar um quadro** não é permissão de transmitir. Não há no projeto código que escreva `RegPaConfig`, `RegFifo` para TX ou `RegOpMode=0x8B`. A configuração RX do SX1278 não foi alterada. A [revisão RF](BENCH_RA02_STAGE2B2_RF_GATE.md) segue aberta: antenas incluídas com os RA-02 são referência inicial, mas ganho, potência conduzida/EIRP e conformidade aplicável ainda devem ser tratados antes de qualquer emissão.

A Resolução 680/2017 da Anatel exige observar os requisitos de conformidade; o Ato 14.448/2017, item 4.1.5, fixa limite de 10 mW EIRP em 433–435 MHz. **Não habilitar TX automaticamente nem ajustar potência por adivinhação.**

## Validação executada em 17/11/2026

Todos os critérios desta etapa passaram no host e nas duas placas. O relatório completo está em [BENCH_RA02_STAGE2B2B_RUN_2026-11-17.md](BENCH_RA02_STAGE2B2B_RUN_2026-11-17.md); capturas seriais: [NODE_A/WROOM-32D](bench-runs/2026-11-17/monitor-node-a-stage2b2b.log) e [NODE_B/DevKit V1](bench-runs/2026-11-17/monitor-node-b-stage2b2b.log).

- Cinco grupos de testes host passaram, incluindo vetores PING, limites e estimativa de airtime.
- NODE_A/ID 1 e NODE_B/ID 2 compilaram em diretórios `build/` e `sdkconfig` independentes, target `esp32`, flash de 4 MB, com ESP-IDF v5.5.6.
- Os firmwares foram gravados nos dispositivos associados aos caminhos USB confirmados. Em ambos, `RegVersion=0x12`, standby `0x89`, perfil RX esperado e RX contínuo `0x8D` foram observados. A janela RX de dez segundos terminou em standby.
- Ambos imprimiram `TX DISABLED` e o plano `frames=3 frame_bytes=15 spacing=2000ms nominal_toa_each=46336us total=139008us`. Esses dados foram apenas planejados; intervalo e contagem não acionaram agendamento nem transmissão.
- Os contadores de recepção ficaram em zero nos dois nós. Isso é esperado sem transmissor. O caminho de leitura física da FIFO continua sem validação por pacote real.
- A revisão do código confirmou que não existe caminho de TX, escrita de potência PA ou FIFO TX. Não houve transmissão RF.
- O relatório e os logs foram publicados em um único commit na branch de bancada; `main` permaneceu intacta.

As verificações de recepção comprovam inicialização e permanência do SX1278 em RX durante a janela observada, não a recepção de um pacote. A transmissão real continua bloqueada pelo [gate de revisão RF](BENCH_RA02_STAGE2B2_RF_GATE.md).

## Próximo incremento (sujeito ao gate RF)

Somente após registrar autorização técnica para a configuração RF, definir uma rotina de **TX limitada e sem disparo no boot**, parametrização de PA justificada com cálculo de EIRP e teste unidirecional A→B. Depois testar B→A, erros de CRC, RSSI/SNR e perda. Um ensaio conduzido/confinado também depende de bancada e instrumentação adequadas. A execução dry-run documentada acima não libera nem inicia esse trabalho de transmissão.

Fontes: [Semtech SX1276/77/78/79 datasheet](https://cdn.sparkfun.com/assets/7/7/3/2/2/SX1276_Datasheet.pdf); [Anatel Ato 14.448/2017](https://informacoes.anatel.gov.br/legislacao/atos-de-requisitos-tecnicos-de-gestao-do-espectro/2017/1139-ato-14448); [Resolução 680/2017](https://informacoes.anatel.gov.br/legislacao/resolucoes/2017/936-resolucao-680).
