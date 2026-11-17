# LoRa-TvBox — Etapa 2B.2: revisão RF e preparação do primeiro enlace

**Estado em 17/11/2026:** pré-TX; **nenhuma transmissão autorizada por este documento**. O [verificador 2B.2E](BENCH_RA02_STAGE2B2E_RF_PREFLIGHT.md) apenas calcula uma triagem de evidências e EIRP; não substitui a avaliação do responsável nem habilita transmissão. Branch `feature/ra02-esp32-bench`. Base: `b960c877` (ambos os RA-02 validados em RX contínuo, sem TX).

## 1. Hardware e evidência disponível

- NODE_A: ESP32-WROOM-32D / RA-02 SX1278; NODE_B: ESP32 DevKit V1 / RA-02 SX1278.
- Ambos em ESP-IDF 5.5.6, `esp32`, com SPI/LoRa standby/RX contínuo validados e logs versionados.
- Perfil RX já verificado por leitura de registradores: 433,920 MHz, BW125, SF7, CR4/5, CRC ativo, cabeçalho explícito, preâmbulo 8, sync 0x12.
- Serão utilizadas inicialmente **as duas antenas fornecidas com os RA-02**, conforme confirmação do responsável. Isso confirma a procedência, **não** especifica ganho dBi nem comprova homologação ou EIRP.
- As duas outras antenas não identificadas ficam fora dos ensaios iniciais.
- O módulo RA-02 é alimentado em 3,3 V (faixa informada pelo fabricante 2,5–3,7 V) e pode exigir corrente TX próxima de 100 mA ou maior, dependendo da configuração. A fonte e o cabeamento devem ser reavaliados antes de TX.
- Inspecionar também a ligação do RA-02 no WROOM, em razão do jumper danificado descoberto na Etapa 1; ele foi substituído e os testes posteriores passaram.

## 2. Requisitos regulatórios — condições de entrada

Para equipamentos de radiação restrita na faixa **433–435 MHz**, o item **4.1.5** do Ato Anatel **14.448/2017** (texto consolidado consultado em 17/11/2026) estabelece **limite de 10 mW EIRP (10 dBm)** e limites separados para emissões fora da faixa (250 nW EIRP até 1 GHz e 1 µW EIRP acima de 1 GHz). O Ato 10.988/2024 excluiu o item 18, referente a bloqueadores, do Ato 14.448; **não** excluiu o item 4.1.5. A Resolução 680/2017, art. 4º, exige certificação emitida ou aceita pela Anatel para equipamentos dessa categoria; o art. 6º contém requisitos sobre a antena comercializada com o equipamento.

A simples seleção de 433,920 MHz **não** autoriza automaticamente uma transmissão nem comprova adequação do conjunto experimental. É necessário verificar o enquadramento e a situação de homologação/certificação aplicáveis à montagem de pesquisa, antes de irradiar sinais.

**Orçamento de EIRP** (estimativa de primeira ordem, não medição):

`EIRP_dBm = P_conduzida_dBm + ganho_antena_dBi - perda_cabos_e_conectores_dB`

Como ganho e perdas não foram medidos ou documentados, **não há potência de PA aprovada para o firmware**. A potência programada no SX1278 não é necessariamente igual à potência conduzida real.

### Checklist obrigatória para liberação de transmissão irradiada

- [ ] Documentar condição regulatória e conformidade/certificação aplicáveis ao conjunto utilizado em pesquisa; consultar responsável técnico/laboratório quando necessário.
- [ ] Identificar antenas padrão, conectores e, se disponível, especificação de ganho; não substituir pelas antenas desconhecidas.
- [ ] Determinar potência máxima de saída **conduzida** aceitável considerando a EIRP e a incerteza das medições; revisar seleção de saída RF do RA-02/SX1278 (PA_BOOST versus RFO).
- [ ] Conferir alimentação estável de 3,3 V, capacidade para picos de TX e aterramento, com a fonte desligada durante ajustes mecânicos.
- [ ] Verificar emissões fora de faixa com equipamento apropriado ou adotar ensaio conduzido/confinado adequado e autorização institucional, em vez de presumir conformidade.
- [ ] Registrar local, data, hardware, perfil RF, potência, responsável e duração planejada do ensaio.
- [ ] Só depois autorizar especificamente a execução de firmware transmissor nos dois nós.

**Alternativa para desenvolvimento anterior à liberação de irradiação:** testes host de serialização e controle de estados, e ensaio conduzido com carga de 50 Ω/atenuação adequada, exclusivamente se houver equipamentos, proteção de receptor e condições de ensaio apropriadas. Não interligar diretamente dois rádios por RF sem proteção e cálculo de atenuação.

## 3. Próximo incremento de código (sem TX executável por padrão)

Preparar separadamente a lógica de enlace e o driver, mantendo controle de liberação de TX explícito e inicialmente desligado:

1. Mensagem experimental curta, versionada: tipo, `sender_id`, contador e conteúdo limitado; não confundir com registro DTN definitivo.
2. Leitura de FIFO RX e verificação de `RxDone`, `PayloadCrcError`, comprimento, cabeçalho explícito, `PktSnrValue` e `PktRssiValue`; contabilizar pacotes válidos, CRC inválido, duplicatas e timeout.
3. Testes host de codificação e limites de buffer, rejeição de mensagens truncadas, contadores e proteção contra retransmissão acidental.
4. TX deve permanecer **desabilitado por padrão**, com comando explícito de autorização, limites rígidos de tamanho, número de pacotes e duração; sem transmissão contínua e sem disparo automático no boot.
5. Separar lógica de enlace da HAL SX1278, preparando adaptação futura para SX1262/Heltec V4.
6. Somente após o gate RF acima: escolher os valores de PA conforme potência medida, habilitar transmissões finitas e medir A→B / B→A, RSSI, SNR, CRC, perdas e recuperação.

## 4. Critérios para marcar Etapa 2B.2 como concluída

- Software: testes de protocolo e build dos dois perfis PASS; configuração de TX desligada por padrão verificada.
- RF: checklist de liberação registrada, parâmetros justificados e ensaio realizado sob condições aprovadas.
- Enlace: pacote curto válido recebido e identificado em ambos os sentidos, com evidência real de RSSI/SNR/perda.
- Logs: arquivo e commit por entrega na branch de bancada, `main` preservada.

## Fontes

- [Anatel — Ato 14.448/2017, item 4.1.5 (texto consolidado)](https://informacoes.anatel.gov.br/legislacao/atos-de-requisitos-tecnicos-de-gestao-do-espectro/2017/1139-ato-14448)
- [Anatel — Resolução 680/2017, arts. 3º–6º (texto consolidado)](https://informacoes.anatel.gov.br/legislacao/resolucoes/2017/936-resolucao-680)
- [Anatel — Ato 10.988/2024, art. 2º](https://informacoes.anatel.gov.br/legislacao/atos-de-requisitos-tecnicos-de-gestao-do-espectro/2024/1969-ato-10988)
- [Ai-Thinker — RA-02 / SX1278](https://docs.ai-thinker.com/en/Ra-02/index.html)
- [Semtech — SX1276/77/78/79 datasheet](https://cdn.sparkfun.com/assets/7/7/3/2/2/SX1276_Datasheet.pdf)
