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
