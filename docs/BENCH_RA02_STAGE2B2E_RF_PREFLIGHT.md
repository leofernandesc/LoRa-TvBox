# Etapa 2B.2E — verificador de pré-TX, informativo e fail-closed

**Branch:** `feature/ra02-esp32-bench`  
**Base validada:** 2B.2D, ambos os nós com 7/7 testes host, FSM embarcada `LOCKED`, staging físico de 15 bytes e RX por 10 segundos. Nenhuma emissão RF.  
**Status desta revisão:** verificador host validado com GCC e sanitizadores. Builds ESP-IDF v5.5.6 PASS nos dois perfis. Hardware desta revisão NÃO TESTADO; gravação proibida nesta execução desacompanhada. Ver [relatório](BENCH_OFFLINE_RUN_2026-11-17.md).

## Motivação

O hardware Ai-Thinker RA-02/SX1278 pode transmitir com potência superior à que foi prevista para a operação de equipamentos de radiação restrita em 433–435 MHz. O item 4.1.5 do Ato Anatel 14.448/2017 estabelece **10 mW EIRP (10 dBm)** nessa faixa e limites adicionais para emissões fora de faixa. O módulo com antena de procedência conhecida ainda não tem ganho real, potência conduzida, perdas, emissões ou condição de certificação documentados neste projeto. **O limite de EIRP não é uma licença nem comprovação de homologação.**

Para evitar que uma configuração futura de PA baseada em suposição passe despercebida, incluímos um módulo puramente computacional `bench_rf_gate.[ch]`.

## Validador de evidências

`ltv_bench_rf_gate_evaluate()` exige que os seguintes itens sejam assinalados somente depois de realmente documentados:

- Autorização e local do ensaio;
- Enquadramento regulatório e conformidade/certificação aplicáveis;
- Ganho de antena documentado;
- Potência **conduzida medida**;
- Emissões fora de faixa verificadas;
- Alimentação e corrente sob TX validadas;
- Montagem de ensaio aprovada.

Os campos numéricos devem estar em **décimos de dB/dBm/dBi**, não em mW ou em números sem escala. O orçamento superior é:

`EIRP_upper_0.1dBm = P_conduzida_0.1dBm + G_antena_0.1dBi - L_alimentacao_0.1dB + U_0.1dB`

A perda de alimentação deve ser um limite inferior documentado, não uma perda otimista. `U` é a margem de incerteza, exigida neste software com **mínimo local conservador de 1 dB**. O limite usado é `100` décimos de dBm (10 dBm). Os limites de plausibilidade do código são somente proteção contra erro de unidade, não substituem a validação elétrica do hardware.

Resultado possível: evidência ausente, entradas inválidas, teto EIRP ultrapassado ou `READY_FOR_HUMAN_REVIEW`. **Nenhum desses resultados libera transmissão**; `READY_FOR_HUMAN_REVIEW` significa apenas que o conjunto hipotético de entradas passou por uma triagem aritmética e deve ser auditado por responsável habilitado.

## Comportamento embarcado

- `main/app_main.c` instancia `ltv_bench_rf_evidence_t = {0}` de propósito, sem dados medidos ou autorização.
- O resultado exigido no boot é `RF PREFLIGHT BLOCKED: missing measured/documented evidence; TX DISABLED`.
- A FSM TX continua `LOCKED`, não existe API de PA/TX, e os passos anteriormente testados (recepção, standby e staging FIFO) ficam preservados.
- **Não criar menuconfig para marcar as evidências como verdadeiras**. Elas têm que ser verificadas fora do firmware, com registros técnicos e revisão humana.
- Não modificar `RegPaConfig`, `RegPaDac`, `RegOpMode=0x8B` ou habilitar transmissões nesta revisão.

## Testes já executados

O novo teste host com GCC `-Wall -Wextra -Werror -pedantic -fsanitize=address,undefined` passou: sem evidências → BLOCKED; caso numérico sintético no limite → READY_FOR_HUMAN_REVIEW; exceder 10 dBm incluindo incerteza → BLOCKED; perda de evidência, unidade suspeita ou incerteza ausente → BLOCKED. **Todos os números do teste são artificiais**, não medições do RA-02.

A suíte existente foi ampliada para **oito grupos**. Os sete grupos anteriores já passaram no Codex no commit 2B.2D; a suíte completa precisa ser repetida. Nenhum novo teste físico foi executado nesta revisão.

## Validação solicitada ao Codex

1. Sincronizar `feature/ra02-esp32-bench` sem alterar `main`, `.config/` ou stashes.
2. Ativar ESP-IDF v5.5.6 target `esp32`, executar `./tools/test_host.sh` (8/8 PASS).
3. Compilar NODE_A/ID 1 e NODE_B/ID 2 com flash 4 MB, perfis e builds independentes.
4. Auditar que `RF PREFLIGHT BLOCKED` é exibido com o objeto de evidências vazio, que a FSM não passa de `LOCKED` e que não existe modo físico TX.
5. Identificar caminhos USB físicos, gravar os dois firmwares RF-off somente após builds PASS e registrar boot, janela RX e verificação de 15 bytes na FIFO, além do log de gate.
6. Publicar relatório/logs em um commit consolidado da branch de bancada, sem merge em `main`; não afirmar que houve medição RF, homologação ou PING real.
7. Em caso de erro de compilação, efetuar correção mínima e repetir testes. **Não marcar como verdadeiros campos de evidência para fazer o build passar.**

## Próximo requisito físico para um PING real

Conferir com o responsável técnico o tipo de teste (conduzido/confinado versus irradiado), certificação aplicável, potência conduzida **medida**, ganho/perda das antenas e conexões, margem de medição, alimentação e emissões fora de faixa. Somente então definir PA por engenharia, revisar o driver TX físico e autorizar especificamente um ensaio limitado. Sem esses elementos, não há justificativa para habilitar emissão.

Referências: [Anatel Ato 14.448/2017](https://informacoes.anatel.gov.br/legislacao/atos-de-requisitos-tecnicos-de-gestao-do-espectro/2017/1139-ato-14448); [Ai-Thinker RA-02](https://docs.ai-thinker.com/en/Ra-02/index.html); [Semtech SX1276/77/78/79](https://uelectronics.com/wp-content/uploads/2026/01/SX1278-Datasheet.pdf).
