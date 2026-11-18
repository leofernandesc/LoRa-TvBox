# Etapa 2B.2M — validação de software

**Data:** 17/11/2026
**Branch:** `feature/ra02-esp32-bench`
**Commit de entrada:** `f9ea3abc81857bd9a86b09d09eae0f8119d8edee`
**Commit da implementação e testes:** `eabc9f1`
**SDK:** ESP-IDF v5.5.6; target `esp32`; flash configurada para 4 MB.

## Resultado

**Software: PASS. Validação física DATA/ACK: PENDENTE / NÃO EXECUTADA.**

Foi implementado o codec DATA/ACK e o modo correspondente da sessão manual,
com reutilização do cabeçalho e da FSM existentes. A mensagem de teste é
`LTV2B2M:HELLO` (13 bytes). NODE_A/ID 1 envia DATA sequência 1 a NODE_B/ID 2.
O ACK de NODE_B referencia exatamente `(origin=1, sequence=1)`. Testes
verificam autorização manual, validação e decodificação, identidade, CRC,
limites, duplicação, timeout, aborto e ausência de retry.

## Testes host

| Execução | Resultado |
|---|---|
| `./tools/test_host.sh` | 19 linhas PASS; inclui quatro grupos DATA/ACK e todos os testes de regressão |
| `SANITIZE=1 ./tools/test_host.sh` | 19 linhas PASS sob AddressSanitizer e UndefinedBehaviorSanitizer |

As saídas estão em [`test-host.log`](bench-runs/2026-11-17/2b2m/test-host.log)
e [`test-host-sanitizers.log`](bench-runs/2026-11-17/2b2m/test-host-sanitizers.log).
As linhas `SIMULATED` da suíte de integração permanecem testes de software e
não representam medições de rádio.

Os quatro novos grupos DATA/ACK passaram: vetores e limites do codec; uma
troca DATA/ACK com autorização e supressão de duplicatas; validação de peer,
destino, CRC, comprimento e identidade do ACK; duplicata conflitante, timeout,
falha sem retry e aborto terminal.

## Builds e auditoria de firmware

Quatro builds independentes passaram em ESP-IDF v5.5.6:

| Build | Papel/ID | DATA/ACK manual | Resultado / binário |
|---|---|---:|---|
| `build/2b2m-node-a-data-ack` | NODE_A / 1 | Sim, opt-in | PASS, 0x37010 bytes |
| `build/2b2m-node-b-data-ack` | NODE_B / 2 | Sim, opt-in | PASS, 0x36e30 bytes |
| `build/2b2m-node-a-default` | NODE_A / 1 | Não | PASS, 0x32550 bytes |
| `build/2b2m-node-b-default` | NODE_B / 2 | Não | PASS, 0x32550 bytes |

As quatro configurações confirmam target ESP32 e flash 4 MB. `tools/audit_firmware.py`
passou nos quatro ELFs. Nos perfis padrão a auditoria confirmou
`manual_RF=False` e ausência dos pontos de entrada `ra02_radio_manual_tx_begin`
e `ra02_radio_manual_tx_stop`; os perfis experimentais têm a função manual
opt-in, mas não iniciam TX no boot e exigem `ARM`/`START`.

Hashes SHA-256 dos quatro binários e resumos completos dos builds estão em
[`firmware-sha256.txt`](bench-runs/2026-11-17/2b2m/firmware-sha256.txt) e
[`bench-runs/2026-11-17/2b2m/`](bench-runs/2026-11-17/2b2m/). Os logs foram
sanitizados para remover caminhos locais do ambiente.

## Execução física

- Gravação nos ESP32: **NÃO REALIZADA**.
- Transmissão RF: **NÃO REALIZADA**.
- DATA real recebido/decodificado e ACK físico validado: **NÃO TESTADO**.
- Nenhum log físico foi criado ou simulado.

O critério físico continua sendo uma DATA válida recebida no NODE_B e seu ACK
correlacionado efetivamente recebido no NODE_A. O [procedimento para uma futura
sessão autorizada](BENCH_RA02_STAGE2B2M_PHYSICAL_PROCEDURE.md) fornece perfis,
comandos e logs esperados. O ACK comprovará somente validação em RAM, não
persistência.
