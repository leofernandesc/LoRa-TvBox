# Etapa 2B.2P — relatório de validação em software

**Data:** 19/11/2026
**Branch:** `feature/ra02-esp32-bench`
**HEAD de referência antes das alterações:** `d6431929310c34e814743e443e0c2fb616cb19db`
**SDK:** ESP-IDF v5.5.6, target `esp32`; flash configurada para 4 MB.

## Resultado

**Implementação 2B.2P: PASS em software/build. Validação física: NÃO EXECUTADA.** Não foi gravado firmware, aberto monitor serial, acessada NVS física nem transmitido RF nesta etapa.

## Testes host

| Execução | Resultado |
|---|---:|
| `./tools/test_host.sh` | 39/39 grupos PASS |
| `SANITIZE=1 ./tools/test_host.sh` (ASan/UBSan) | 39/39 grupos PASS |

Os testes incluem formato ACK_DURABLE separado do ACK volátil, autorização manual, armazenamento confirmado antes do ACK, falha de persistência sem ACK positivo, deduplicação idempotente, conflito para mesmo ID com conteúdo diferente, recuperação em reinicialização simulada, retenção da cópia no emissor, confirmação correlacionada e timeout/aborto sem retry. Também permanece coberto o decoder de snapshots v1 do NODE_A e a migração para v2 em mutação confirmada.

## Builds ESP-IDF e auditorias ELF

Quatro diretórios independentes, com seus `sdkconfig` preservados:

| Perfil | Build | Auditoria ELF |
|---|---|---|
| NODE_A padrão, TX bloqueado | `build/2b2p-node-a-locked` — PASS | PASS; `manual_RF=False`, `queue_session=False` |
| NODE_B padrão, TX bloqueado | `build/2b2p-node-b-locked` — PASS | PASS; `manual_RF=False`, `queue_session=False` |
| NODE_A fila experimental | `build/2b2p-node-a-inbox` — PASS | PASS; sessão manual opt-in, sem símbolos de simulação host |
| NODE_B inbox experimental | `build/2b2p-node-b-inbox` — PASS | PASS; inbox/durable ACK incluídos, sem símbolos de simulação host |

O target e o tamanho de flash foram verificados como `esp32` e 4 MB. As duas imagens experimentais continuam sendo apenas builds: a auditoria não substitui gravação ou teste em hardware. O NODE_B experimental inclui a abertura da inbox independente e a importação persistente; o NODE_A não inclui esse caminho de receptor.

## Revisão de falha e correção

A revisão encontrou uma janela em que `ltv_link_session_storage_complete()` poderia aceitar um resultado persistido entregue depois do prazo de armazenamento. O controlador agora encerra em `TIMEOUT`, consome a autorização e recusa ACK quando `now_us >= deadline_us`. Um caso host específico valida que nenhum ACK é emitido nesse cenário. A DATA pode ter sido gravada antes do retorno tardio; a deduplicação permite uma confirmação futura apenas em nova sessão manual.

Os logs de inicialização da inbox também foram ajustados para não apresentar `next_sequence` local como contador das mensagens recebidas, cujas sequências pertencem às origens.

## Limites

- Não houve gravação, boot, comando UART, acesso físico à NVS ou ensaio RF.
- Recuperação física da inbox do NODE_B após reset ainda precisa ser testada.
- Os testes não demonstram resistência a interrupção de energia durante `nvs_commit`, endurance da flash nem entrega a gateway/TV Box.
- `ACK_DURABLE` não tem autenticação criptográfica nesta etapa e significa somente commit local concluído pelo NODE_B.
- Uma falha após commit e antes do ACK pode deixar a mensagem salva sem confirmação observada; nova sessão autorizada pode confirmar a duplicata idêntica sem criar outra cópia.
