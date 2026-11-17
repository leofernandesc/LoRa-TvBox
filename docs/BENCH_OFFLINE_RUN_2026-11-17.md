# Execução offline autônoma — 17/11/2026

Base sincronizada por fast-forward: `c9702aa6c3a67cb8ce146d157a6efbb4c3ba139c`.
Branch `feature/ra02-esp32-bench`. `.config/`, stash e main preservados.

## Marco 1 — preflight 2B.2E

8/8 grupos host PASS, também com AddressSanitizer/UndefinedBehaviorSanitizer.
SDK existente ESP-IDF v5.5.6; Xtensa GCC 14.2.0; target esp32, flash 4MB.
Builds incrementais PASS em `build/stage2b2d-node-a-4mb` (NODE_A/1) e
`build/stage2b2d-node-b-4mb` (NODE_B/2), configurações independentes preservadas.
`tools/audit_firmware.py` verificou target, capacidade, ausência da macro host e
símbolos de simulação nos ELFs; análise da whitelist de modos preserva sleep,
standby e RX, sem escrita PA ou modo TX.

O preflight tem entradas zeradas no app; READY_FOR_HUMAN_REVIEW é somente uma
triagem, não armamento. Valores dos testes são sintéticos. EIRP inclui margem
mínima local de 1 dB; flags não fornecem caminho para desbloqueio da FSM.
Não há novas medições regulatórias/elétricas. Hardware desta revisão NÃO TESTADO.
Nenhum dispositivo foi acessado, gravado ou usado para transmitir nesta execução.

Reprodução: `./tools/test_host.sh`; sanitizadores: `SANITIZE=1 ./tools/test_host.sh`.

## Marcos 2 e 3 — enlace inteiramente simulado

Adaptador mínimo e backend limitado em link_transport; contrato sem registradores.
A FSM/codec/plan/tracker reais são reutilizados. Nenhum timer RF foi adicionado.
Produção recusa envio; host_link fica fora do CMake e falha com ESP_PLATFORM.
O teste básico e o E2E passaram normalmente e com ASan/UBSan. Nenhuma correção
no codec, tracker ou FSM existente foi necessária. Detectamos durante a revisão
do novo controlador que eventos DONE tardios repetidos poderiam incrementar
mais de uma vez o contador timeout; o contador agora só avança na transição e
há regressão específica no E2E. SAFE falho permanece erro explícito.

A→B e B→A: 3/3 quadros de 15 bytes válidos em cada cenário. Perda/duplicação/
reordenação: 3 SEND aceitos, 4 eventos entregues (incluindo cópias), 2 válidos,
2 duplicados/antigos, 1 lacuna histórica. Corrupções injetadas: 1 CRC inválido,
3 malformados e 1 peer inesperado, seguidos de um quadro válido. Deadline sem
TxDone: 1 timeout, zero retry. Abortos e falhas de backend testados.
Todas essas métricas são SIMULATED; não representam RF, perdas medidas ou RSSI.

Builds finais dos dois perfis e auditorias ELF PASS, mantendo TX bloqueado e
sem símbolos host. Hardware desta revisão NÃO TESTADO; sem flash ou acesso serial.
Workflow host.yml executa suíte normal e sanitizada no GitHub sem hardware.
Ver detalhes e limites em LINK_TRANSPORT.md.

## Marco 4 — preparação física

Plano futuro de driver, recuperação e primeiro PING em FIRST_RF_PING_PROCEDURE.md;
checklist de evidências/instrumentos no gate RF. Fontes Anatel, Ai-Thinker e
datasheet Semtech Rev.7 consultados em 17/11/2026. O download oficial Semtech
Salesforce não forneceu PDF nesta sessão; leu-se a cópia do documento do
fabricante distribuída pela SparkFun. Nenhum requisito foi marcado como cumprido
sem evidência. Caminho PA da revisão física, ganho de antena, potência conduzida,
perdas, incerteza, alimentação sob TX, emissões e enquadramento seguem pendentes.
Nenhum comando PA/TX foi implementado. Não houve flash nem acesso ao hardware.
