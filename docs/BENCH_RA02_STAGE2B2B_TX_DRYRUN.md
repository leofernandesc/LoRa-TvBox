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

## Critérios para validar esta entrega no Codex

1. Sincronizar a branch sem modificar `main`, sem sobrescrever `.config/` ou stashes locais.
2. Ativar ESP-IDF v5.5.6, target `esp32`; executar `./tools/test_host.sh` (cinco grupos PASS).
3. Compilar NODE_A/ID 1 e NODE_B/ID 2 com `sdkconfig`/diretórios separados e flash 4 MB.
4. Auditar a **ausência de caminho TX** e a manutenção da configuração de RX.
5. Se ambos os builds passarem, identificar os dispositivos por caminho USB físico antes de gravar, capturar logs de `TX LOCKED (DRY RUN)`, RX contínuo e retorno a standby. Não iniciar TX.
6. Registrar resultados e publicar um único commit de evidências/correções na branch de bancada; manter `main` intacta.

## Próximo incremento (sujeito ao gate RF)

Somente após registrar autorização técnica para a configuração RF, definir uma rotina de **TX limitada e sem disparo no boot**, parametrização de PA justificada com cálculo de EIRP e teste unidirecional A→B. Depois testar B→A, erros de CRC, RSSI/SNR e perda. Um ensaio conduzido/confinado também depende de bancada e instrumentação adequadas.

Fontes: [Semtech SX1276/77/78/79 datasheet](https://cdn.sparkfun.com/assets/7/7/3/2/2/SX1276_Datasheet.pdf); [Anatel Ato 14.448/2017](https://informacoes.anatel.gov.br/legislacao/atos-de-requisitos-tecnicos-de-gestao-do-espectro/2017/1139-ato-14448); [Resolução 680/2017](https://informacoes.anatel.gov.br/legislacao/resolucoes/2017/936-resolucao-680).
