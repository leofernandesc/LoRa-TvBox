# Etapa 2B.2L — validação de software da sessão PING/PONG

**Resultado:** implementação, testes host, builds ESP-IDF e auditoria de ELF
PASS. **Sessão física: NÃO EXECUTADA.** Nenhum firmware foi gravado e nenhum
quadro RF foi transmitido nesta etapa.

## Escopo e revisão

- Branch de bancada: `feature/ra02-esp32-bench`.
- Base de implementação: `ca0547fc8ec14153231a93ac66cdae2fa2118c36`.
- Data de validação: 17/11/2026.
- SDK instalado: ESP-IDF v5.5.6; target `esp32`; toolchain Xtensa GCC
  `esp-14.2.0_20260121`.
- O checkout foi atualizado por fast-forward até o contrato antes da alteração.
  O `main`, `.config/` e o stash preexistente foram preservados.

O protocolo mantém o cabeçalho de 11 bytes, o PING legado tipo `0x01` e o
payload legado de quatro bytes. O tipo PONG `0x02` usa, junto ao PING de
sessão, payload de oito bytes: marcador ASCII e nonce de 32 bits big-endian.
Assim, cada quadro de sessão mede 19 bytes. O nonce serve apenas para
correlacionar a resposta; não autentica o peer nem garante unicidade entre
boots.

NODE_B só passa de `IDLE` para `ARMED` ao receber `ARM` pela UART0. NODE_A só
cria a tentativa única ao receber `START`. Um PING recebido e validado inicia
uma espera de 100 ms; a autorização de resposta é consumida antes do staging
da FIFO. O driver usa o timeout de TxDone já existente de 500 ms; NODE_A
espera até 2 s por PONG depois de TxDone e do retorno a RX. Erro, timeout ou
aborto encerra a sessão sem retry. A janela inicial de 180 s limita a espera
ociosa por comando; não encurta o prazo de PONG nem o prazo iniciado por ARM.

A imagem padrão mantém TX bloqueado. A imagem de sessão requer explicitamente
`CONFIG_LTV_MANUAL_RF_PING=y` e
`CONFIG_LTV_MANUAL_PING_PONG_SESSION=y`; inicialização e reset não enviam
quadros. A imagem manual anterior continua compilável e conserva o comando
`PING` e o quadro legado de 15 bytes. O atraso de 10 ms antes da leitura de
`RegOpMode` na transição manual para TX foi preservado, assim como frequência,
modulação e potência nominal existentes.

## Testes host

`./tools/test_host.sh`: **15/15 grupos PASS**. `ASAN_OPTIONS=detect_leaks=0
SANITIZE=1 ./tools/test_host.sh`: **15/15 grupos PASS** com AddressSanitizer e
UndefinedBehaviorSanitizer.

Os novos testes verificam vetores exatos de PING e PONG, compatibilidade do
PING legado, sucesso lógico A→B→A, autorização explícita, peer, sequência,
tipo, versão, CRC, comprimento e nonce. Também cobrem duplicatas, janela e
timeout, falha de envio que consome a autorização, aborto e ausência de uma
segunda tentativa. O parser preserva a rejeição de linhas inválidas/longas e
recupera-se para um comando válido seguinte.

Logs integrais da suíte estão em:

- [host-tests.log](bench-runs/2026-11-17/2b2l/host-tests.log)
- [host-tests-sanitized.log](bench-runs/2026-11-17/2b2l/host-tests-sanitized.log)

## Builds e auditorias

Seis builds independentes passaram com target `esp32`, flash configurada para
4 MB e `sdkconfig`/diretórios separados:

| Perfil | Configuração | Resultado | BIN / SHA-256 |
|---|---|---|---|
| NODE_A padrão | `sdkconfig.bench-node-a.defaults` | PASS, TX manual ausente | 206.144 bytes; `1f601900745b0100e53a3d7fd294dc6660d4cfb05f1cdb6a77f12bfb8f072b62` |
| NODE_B padrão | `sdkconfig.bench-node-b.defaults` | PASS, TX manual ausente | 206.144 bytes; `82695d353e3d5c3f0a937c84c6b63b52da5e8227766b9c4714f310b9b6d729bc` |
| NODE_A sessão | `sdkconfig.bench-node-a-session.defaults` | PASS, sessão opt-in | 223.120 bytes; `e34ded1cb8522e9101006a0b0a289fdca68e217992a69c01b06c1670e4162456` |
| NODE_B sessão | `sdkconfig.bench-node-b-session.defaults` | PASS, sessão opt-in | 222.816 bytes; `f4e54a643e42d99b19c36d28afe1476a2bbe415e2ba2ad0b20e34e0b0ca67268` |
| NODE_A manual legado | `sdkconfig.bench-node-a-manual.defaults` | PASS, PING legado | 218.672 bytes; `67f4e87a43057a6872ab83b03ea36f9f8d5d8245f0b6567adc7f32d10a71b5b6` |
| NODE_B manual legado | `sdkconfig.bench-node-b-manual.defaults` | PASS, PING legado | 218.672 bytes; `4912b2801ce1431b0f751065458367817d3ac18cd7644d1e054ba8a9a3596b1e` |

`tools/audit_firmware.py` passou nos seis ELFs. Verificação adicional confirmou
que os dois perfis padrão não exportam `ra02_radio_manual_tx_begin`,
`ra02_manual_tx_feed` ou `ltv_manual_ping_run`; os dois perfis de sessão
incluem o app de sessão e as rotinas manuais de rádio, sem símbolos host-only
de simulação. Os dois perfis manuais legados não selecionam o app 2B.2L.
Configuração e hashes estão em
[image-sha256.txt](bench-runs/2026-11-17/2b2l/image-sha256.txt), auditorias em
[elf-audits.log](bench-runs/2026-11-17/2b2l/elf-audits.log), versão do SDK em
[idf-version.log](bench-runs/2026-11-17/2b2l/idf-version.log) e saídas dos
builds no mesmo diretório.

Durante a primeira compilação do app de sessão foram encontrados e corrigidos
dois erros de integração em tempo de compilação: o encoder retorna `bool` (não
um enum `LTV_LINK_ENCODE_OK`) e a validação papel/ID foi substituída por
assertivas de configuração que efetivamente rejeitam os IDs incorretos. Os
builds finais de NODE_A e NODE_B passaram após essas correções. As capturas da
tentativa inicial e dos builds finais estão em
[`bench-runs/2026-11-17/2b2l/`](bench-runs/2026-11-17/2b2l/); os prefixos de
diretório locais foram removidos dessas cópias de log.

## Evidência física e pendências

O enlace físico PING da 2B.2K continua sendo a evidência física anterior. Esta
validação não confirma a nova sessão, o quadro de 19 bytes ou o PONG em rádio.
Não houve flash, monitor serial de placa, `TxDone`, `RxDone`, RSSI ou SNR
coletado nesta etapa. A validação física futura deve observar `TxDone` do
PING em A, PING válido em B, `TxDone` do PONG em B e PONG válido em A. Consulte
o [procedimento curto](BENCH_RA02_STAGE2B2L_SESSION_PROCEDURE.md).
