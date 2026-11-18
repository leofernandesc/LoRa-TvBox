# Etapa 2B.2N — validação de software

## Ambiente e escopo

- Repositório: LoRa-TvBox, branch feature/ra02-esp32-bench.
- ESP-IDF: v5.5.6; target esp32.
- Validação realizada em host e por compilação cruzada; nenhuma placa foi gravada.
- Nenhuma transmissão RF foi realizada.

## Resultados

- ./tools/test_host.sh: PASS, 24 linhas PASS na suíte; inclui codec/sessão, parser, fila, DATA/ACK com mensagem selecionada, timeout e retenção do item.
- SANITIZE=1 ./tools/test_host.sh: PASS com AddressSanitizer e UndefinedBehaviorSanitizer.
- Build NODE_A: PASS, perfil experimental de fila, node ID 1, ESP32, flash 4 MB, sdkconfig e diretório de build independentes.
- Build NODE_B: PASS, perfil experimental de fila, node ID 2, ESP32, flash 4 MB, sdkconfig e diretório de build independentes.
- Auditorias ELF: PASS nos dois perfis 2B.2N, nos dois perfis padrão e nos dois perfis DATA/ACK revalidados após extrair o envio físico compartilhado. Os perfis padrão não incluem os símbolos de TX manual nem a entrada do modo fila.

## Cobertura objetiva

1. Inserir e recuperar múltiplas mensagens, preservando conteúdo e destino.
2. Atribuir identificadores por origem e sequência não reciclada durante a vida da fila.
3. Rejeitar inserção quando a fila está cheia, sem alterar itens existentes.
4. Selecionar DATA pela fila, exercitar codec e FSM DATA/ACK e marcar ACKED_VOLATILE somente após ACK correspondente.
5. Manter o item na fila depois de ACK; remoção exige DROP explícito e estado terminal.
6. No timeout, marcar FAILED, reter o conteúdo e impedir novo envio na mesma sessão; não existe retry automático.
7. Parser aceita ADD/LIST/SEND/STATUS/DROP válidos e rejeita IDs zero, overflow, sufixos e linhas longas.
8. O host não inicializa rádio nem envia RF; o firmware padrão permanece com TX bloqueado. A imagem de fila é uma configuração experimental manual.

Os testes host não validam RX/TX físico, persistência, comportamento após reset nem armazenamento durável. O estado ACKED_VOLATILE é deliberadamente distinto de uma confirmação de persistência.

## Evidência de build

Comandos usados:

    idf.py -B build/2b2n-node-a-queue -D "SDKCONFIG=$PWD/build/2b2n-node-a-queue/sdkconfig" -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-a-dtn-queue.defaults" build
    idf.py -B build/2b2n-node-b-queue -D "SDKCONFIG=$PWD/build/2b2n-node-b-queue/sdkconfig" -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-b-dtn-queue.defaults" build

As auditorias verificam target esp32, flash 4 MB, ausência de símbolos host-only e presença condicional da entrada de fila/TX manual. Logs do ESP-IDF, testes e auditorias estão em docs/bench-runs/2026-11-18/2b2n/. Os dois builds DATA/ACK anteriores também foram recompilados para validar a extração do helper compartilhado.

## Evidências versionadas

- Versão do SDK: docs/bench-runs/2026-11-18/2b2n/idf-version.log.
- Testes host e sanitizadores: host-tests.log e host-sanitizers.log.
- Builds NODE_A/NODE_B de fila, padrão e regressão DATA/ACK: logs build-*.log.
- Configurações efetivas e auditorias ELF: profile-configs.log e elf-audits.log.

## Execução física posterior

Esta validação de software não gravou placas. A sessão física posterior, em 18/11/2026, está documentada em [BENCH_RA02_STAGE2B2N_PHYSICAL_RUN_2026-11-18.md](BENCH_RA02_STAGE2B2N_PHYSICAL_RUN_2026-11-18.md), com logs de flash e monitor em `docs/bench-runs/2026-11-18/2b2n-physical/`. O fluxo da mensagem passou. A revisão do código confirmou TX→standby verificado→RX contínuo; RX é o estado ocioso intencional do serviço. Preserva-se o fato de que não houve readback final de `RegOpMode=0x89` após a consulta.
