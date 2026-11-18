# Etapa 2B.2L — contrato de sessão PING/PONG

Este contrato foi publicado antes da implementação para fixar o formato e os
limites da sessão. O firmware e os testes host foram implementados e compilados
na [validação de software 2B.2L](BENCH_RA02_STAGE2B2L_SOFTWARE_VALIDATION.md).
Essa validação de software, por si só, não habilita a configuração padrão nem
comprova uma sessão física. Em 17/11/2026, uma sessão física controlada também passou nos dois
nós: um PING e um PONG correlacionado, CRC/peer/sequência/nonce válidos e
standby restaurado. Consulte o [relatório da sessão física e logs seriais]
(BENCH_RA02_STAGE2B2L_FIRST_PHYSICAL_SESSION_2026-11-17.md). O resultado não
habilita TX na configuração padrão nem caracteriza alcance ou conformidade
regulatória.

## Regras de operação

- Os dois firmwares devem iniciar sem transmissão RF. NODE_B só pode responder
  depois de uma autorização local explícita e limitada a uma sessão; NODE_A
  inicia a sessão apenas por comando local explícito.
- O limite é **um PING e um PONG por sessão**, sem retransmissão automática,
  envio periódico, beacon, descoberta ou DTN. Uma autorização é consumida
  quando ocorre uma tentativa de envio, inclusive se TX falhar.
- NODE_B valida cabeçalho, CRC físico, `sender_id=1`, tipo, sequência,
  nonce e estado `ARMED` **antes** de preparar a FIFO TX da resposta. Um
  PING inválido, duplicado, de outro peer ou fora da sessão não provoca RF.
- NODE_A valida `sender_id=2`, tipo PONG, nonce ecoado e estado de espera
  antes de concluir. Um `TxDone` isolado não representa entrega.
- Após `COMPLETE`, `TIMEOUT` ou `ABORTED`, cada nó deve retornar a RX ou
  standby verificável, sem novos envios até nova autorização explícita.
- `TxDone` tem timeout de 500 ms (já usado pelo driver manual); timeout
  de resposta proposto de 2.000 ms **após** retorno do NODE_A a RX. Esses
  prazos são limites de software, não garantia de entrega. Falha SPI/IRQ
  inesperada aborta, sem retry.
- Reutilizar a espera de 10 ms após selecionar `RegOpMode=0x8B` antes do
  readback, comprovada na 2B.2K. Preservar o perfil físico validado e a
  potência nominal +2 dBm PA_BOOST; nenhuma elevação automática.

## Quadro experimental proposto

O codec atual usa cabeçalho fixo de 11 bytes: magic `LT` (2), versão (1),
tipo (1), sender ID BE (2), sequência BE (4), comprimento (1) e payload.
**Manter o PING legado tipo `0x01` válido**. Adicionar tipo `0x02` para PONG
com teste de regressão. A imagem manual legada continua aceitando o comando
local `PING` e enviando o quadro de 15 bytes; a imagem de sessão usa apenas
`ARM`/`START` e quadros de 19 bytes.

Para correlacionar a resposta sem fingir autenticação, propor payload de
8 bytes em cada quadro: os 4 caracteres ASCII `PING` ou `PONG`, seguidos de
um **nonce de sessão de 32 bits big-endian**. NODE_A gera um nonce não nulo
quando autorizado; NODE_B apenas o ecoa. O nonce é identificador de teste,
**não** chave, MAC, prova de autenticidade nem identificador DTN persistente.
O firmware deve não reutilizar voluntariamente um nonce dentro da mesma
inicialização; não supor unicidade criptográfica entre boots.

### Vetores de interoperabilidade

Valores de exemplo: nonce `0x12345678`, sequência `1`, remetente NODE_A `1`
no PING e NODE_B `2` no PONG. Cada quadro ocupa **19 bytes**, com CRC LoRa
de hardware à parte (não é parte dos 19 bytes).

| Quadro | Hex exato (19 bytes) |
|---|---|
| A→B PING | `4c 54 01 01 00 01 00 00 00 01 08 50 49 4e 47 12 34 56 78` |
| B→A PONG | `4c 54 01 02 00 02 00 00 00 01 08 50 4f 4e 47 12 34 56 78` |

O mesmo nonce com `sender_id` incorreto, tipo incorreto, sequência inesperada,
payload truncado ou CRC físico inválido **não pode concluir a sessão nem
provocar uma resposta**. Um PONG com nonce diferente deve ser rejeitado.
Para esse perfil (SF7/BW125/CR4/5, preâmbulo 8, CRC ON), o airtime nominal
calculado para 19 bytes é **51.456 µs por quadro** (102.912 µs no total).
Isso não é medição RF nem cálculo de conformidade EIRP.

## Sequência da sessão

1. `ARM` local no NODE_B: prepara somente estado de autorização e RX; zero RF.
2. `START` local no NODE_A: gera nonce, codifica o PING e transmite uma vez.
3. NODE_A observa `TxDone`, deixa TX, confirma RX e aguarda resposta.
4. NODE_B recebe e valida PING. A resposta pode usar uma espera curta e
   limitada (proposta: 100 ms) para permitir a transição do NODE_A a RX.
5. NODE_B transmite PONG uma única vez; confirma `TxDone` e volta a RX ou
   standby. NODE_A aceita somente PONG correlacionado ao nonce pendente.
6. Os dois registram resultado e desarmam. Nenhum novo TX depois do limite.

O `ARM` e o `START` são comandos de **controle locais** (UART0 ou equivalente),
não pacotes RF de negociação. Autorização do NODE_B não é persistente após
reset. O primeiro ensaio deve ser supervisionado e realizado apenas sob as
condições RF permitidas e informadas para a bancada.

## Critérios verificáveis em host

| Caso | Comportamento esperado |
|---|---|
| Boot de ambos | Nenhum comando SEND/TX |
| B desarmado recebe PING válido | Nenhum PONG |
| A não iniciado recebe PONG | Não conclui sessão |
| PING com CRC ausente/inválido | Sem PONG |
| Peer/versão/tipo/nonce inválido | Rejeição sem TX |
| PING duplicado | No máximo uma resposta |
| Resposta correta | A completa; dois quadros físicos no total |
| PONG de nonce diferente | A não completa |
| TxDone ausente | Timeout, standby, zero retry |
| PONG ausente após 2.000 ms | Timeout, zero retry |
| Erro de SPI, FIFO ou transição de modo | Abort, sem envio adicional |
| Nova ordem após COMPLETE sem rearme | Sem TX |
| Build normal | Caminho físico TX ausente/bloqueado |

Os testes devem conferir **contagem de tentativas e de TX**, não apenas
estado final, e distinguir resultados `SIMULATED` de eventos observados em
rádio. A FSM embarcada não deve importar `LTV_BENCH_HOST_TX_SIM_ONLY`.

## Fronteiras de integração

- `link_packet`: extensão mínima do tipo PONG, preservando o formato e os
  vetores PING existentes. Validar novos vetores e regressões do codec.
- `link_transport` / tracker: eventos de RX, duplicata, peer e resposta,
  sem acoplamento à SPI.
- `ra02_radio`: somente a imagem experimental explicitamente habilitada
  pode usar PA e modo TX; testar IRQ/standby com os contratos existentes.
- `main`: comandos locais, autorização e relatórios. Evitar loops de TX
  que possam escapar do limite por sessão.

**Status:** implementação, validação host, builds independentes, auditorias
ELF e uma sessão PING/PONG física concluídas. A evidência física limita-se à
execução de bancada em 17/11/2026 descrita no
[relatório](BENCH_RA02_STAGE2B2L_FIRST_PHYSICAL_SESSION_2026-11-17.md). O
[procedimento da bancada](BENCH_RA02_STAGE2B2L_SESSION_PROCEDURE.md) continua
disponível para repetição.
