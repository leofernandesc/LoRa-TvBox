# Etapa 2B.2O — validação em software

## Escopo e classificação

Esta revisão validou a persistência por teste host com backend de memória, sanitizers, builds ESP-IDF e auditorias ELF. **Na data desta execução, a validação física da NVS após reset/ciclo de alimentação estava pendente.** Ela foi concluída posteriormente no NODE_A; veja [o relatório físico de 18/11/2026](BENCH_RA02_STAGE2B2O_PHYSICAL_VALIDATION_2026-11-18.md). Não houve flash, reset de hardware, ensaio de corte de energia nem transmissão RF durante a execução de software descrita aqui.

ESP-IDF: v5.5.6, instalado em `$HOME/.espressif/v5.5.6/esp-idf`; ferramentas isoladas em `$HOME/.espressif/lora-v5.5.6`. Target `esp32`; flash de 4 MB.

## Resultados

- `./tools/test_host.sh`: 28 linhas de teste/grupo `PASS`, incluindo persistência, sequência esgotada e incompatibilidade de identidade/capacidade.
- `SANITIZE=1 ./tools/test_host.sh`: os mesmos 28 `PASS` com AddressSanitizer e UndefinedBehaviorSanitizer.
- Builds ESP-IDF v5.5.6: NODE_A fila/NVS ID 1, NODE_B fila/NVS ID 2, NODE_A padrão ID 1 e NODE_B padrão ID 2 — 4/4 PASS, todos target `esp32`, flash 4 MB.
- Auditoria ELF: 4/4 PASS; NVS/persistência presentes somente nos dois perfis experimentais de fila. Perfis padrão sem sessão manual, backend NVS ou símbolos de simulação host.
- `git diff --check`: executado antes da publicação. Os logs serial brutos da evidência 2B.2N anterior têm whitespace final em linhas de captura vazias; foram mantidos byte a byte no commit documental, com a checagem documental feita sem esses logs.

## Casos de alto valor exercitados

1. A fila é criada vazia quando o backend responde NOT_FOUND.
2. Três mensagens são inseridas e recuperadas após reconstruir as instâncias; IDs, destino, bytes de conteúdo, capacidade, estados e próxima sequência são preservados.
3. `PENDING`, `FAILED` e `ACKED_VOLATILE` permanecem com suas semânticas após abertura.
4. `DROP` confirmado persiste remoção, sem reciclar o próximo ID.
5. `IN_FLIGHT` salvo antes da tentativa é convertido em `FAILED`, salvo e restaurado sem nova tentativa automática.
6. Falha de `save` não altera a fila RAM nem retorna ID como persistido; a instância congela novas mutações até reabertura.
7. Falha ao gravar `DROP` mantém a mensagem. Snapshot com CRC inválido, versão desconhecida, conteúdo inválido ou falha de leitura bloqueia abertura e não chama `save` para substituir os bytes.
8. Esgotamento da sequência em `UINT32_MAX` sobrevive ao snapshot sem reutilização; snapshots ligados a outro node ID ou capacidade são recusados sem regravação.
9. A auditoria verifica que `dtn_queue_nvs` não chama `nvs_flash_erase` e que os símbolos do backend não aparecem no ELF padrão.

Os testes de persistência utilizam um mock determinístico em memória. Eles validam o formato binário, transações da camada de repositório e comportamento de erro; não simulam o algoritmo interno de NVS, power-cut no meio de uma gravação ou retenção física em flash.

## Falha de build encontrada e correção

A primeira configuração dinâmica da dependência do componente NVS não entregou seus include paths ao `main` durante a descoberta de dependências do ESP-IDF; o build parou em `dtn_queue_nvs.h: No such file or directory`. A dependência foi declarada no componente principal para a análise CMake do IDF. O código do serviço continua compilado condicionalmente ao perfil de fila, e as auditorias ELF verificam que o backend não é incorporado aos firmwares padrão. A tentativa inicial e o build corrigido estão preservados em `build-node-a-first-attempt.log` e `build-node-a.log`.

## Review e alterações pontuais

A revisão completa das camadas está em [BENCH_RA02_STAGE2B2O_ENGINEERING_REVIEW.md](BENCH_RA02_STAGE2B2O_ENGINEERING_REVIEW.md). Ela registra os pontos fortes, limites atuais, dependências em relação ao SX1278, implicações de commit ambíguo, latência síncrona, endurance e semântica do ACK. A revisão corrigiu somente o rótulo de erro para snapshot acima do limite/corrompido e acrescentou teste de esgotamento de sequência e de snapshot associado a outro node ID/capacidade. Não houve mudança de frequência, potência, PA ou comportamento físico de rádio.

## Limites e validação física posterior

- A compilação, isoladamente, confirma compatibilidade de API, não funcionamento físico da NVS. A recuperação local foi confirmada depois no NODE_A; isso não valida cortes de energia no meio de uma gravação.
- O procedimento executado e seus resultados estão em [BENCH_RA02_STAGE2B2O_PHYSICAL_VALIDATION_2026-11-18.md](BENCH_RA02_STAGE2B2O_PHYSICAL_VALIDATION_2026-11-18.md). O ensaio adicionou três itens ao longo das etapas, reiniciou NODE_A e confirmou recuperação sem transmitir RF.
- Não foram medidos desgaste de flash, comportamento com corte de alimentação durante `nvs_commit`, retenção sob brownout ou recuperação de partição NVS danificada.
- `ACKED_VOLATILE` continua registrando recebimento validado apenas em RAM no destino; nenhuma persistência remota foi adicionada.
- O backend host injeta falha de gravação antes de atualizar o mock, mas não simula todas as situações de resultado ambíguo de flash. O código congela novas mutações após qualquer erro; se `ADD` não for confirmado, após reabertura é prudente executar `LIST` antes de repetir o comando.

## Evidências versionadas

Versão do IDF, testes host, sanitizers, logs dos quatro builds, resumo de configurações e auditorias ELF estão em `docs/bench-runs/2026-11-18/2b2o/`. Os diretórios de build e `sdkconfig` completos permanecem em `build/` (ignorado pelo Git); os perfis de configuração reproduzíveis estão nos arquivos `sdkconfig.bench-node-*.defaults` versionados.
