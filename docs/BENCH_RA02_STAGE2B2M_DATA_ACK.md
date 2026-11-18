# Etapa 2B.2M — mensagem DATA com ACK

## Escopo

Esta etapa acrescenta uma troca experimental de aplicação, reutilizando o
codec binário, o transporte de sessão e o driver RA-02/SX1278. O escopo é uma
mensagem DATA e um ACK por sessão. A sessão começa apenas com os comandos
UART manuais; não há envio no boot, retry, persistência, DTN ou autenticação.

O ACK significa somente que o outro nó recebeu o quadro, validou CRC e campos
do protocolo e decodificou o conteúdo em RAM. Não é confirmação de gravação em
armazenamento nem de encaminhamento.

## Quadro

O cabeçalho de 11 bytes existente continua sendo usado: magic `LT`, versão,
tipo, `sender_id`, sequência e comprimento do payload, todos os campos
multibyte em big-endian. O limite existente de payload do protocolo é 32 bytes.

O ID da mensagem DATA é `(origin_node_id, sequence)`: a origem é o
`sender_id` do quadro e o número de sequência é o campo já existente. DATA
não repete a origem dentro do payload.

| Quadro | Payload | Referência |
|---|---|---|
| DATA (`0x03`) | `destination_id` u16 BE seguido pelos bytes da aplicação | origem e sequência no cabeçalho |
| ACK (`0x04`) | `data_origin_id` u16 BE | `sender_id` é o nó que confirma; sequência ecoa a DATA |

O comprimento do conteúdo DATA é derivado do comprimento de payload do
cabeçalho menos os dois bytes de destino. Isso evita duplicar um campo de
comprimento. Conteúdo vazio é inválido; o máximo é 30 bytes. O modem LoRa usa
CRC habilitado; a camada de sessão só aceita eventos marcados `crc_ok`.

A instância fixa da primeira prova é o texto ASCII `LTV2B2M:HELLO` (13 bytes),
de NODE_A/ID 1 para NODE_B/ID 2, com sequência 1. O payload DATA tem 15 bytes
e o quadro completo 26 bytes. O ACK tem payload de 2 bytes e quadro completo
de 13 bytes. O ACK corresponde a `(1, 1)` e é enviado por NODE_B/ID 2.

## Máquina da sessão

1. NODE_B arma a sessão com `ARM`; essa autorização vale por uma janela
   limitada e não autoriza resposta a uma DATA inválida.
2. NODE_A inicia com `START`, consome sua única tentativa e transmite DATA.
3. NODE_B exige CRC, formato/versão, tipo DATA, peer esperado, destino local,
   sequência diferente de zero e conteúdo dentro dos limites.
4. DATA aceita gera no máximo uma ação SEND_ACK após o atraso de resposta
   já usado pela sessão PING/PONG. A autorização é consumida antes do staging
   físico da única tentativa ACK.
5. NODE_A aceita ACK apenas no estado WAIT_ACK, do peer esperado, com a origem
   da DATA igual ao nó local e a sequência exata da mensagem pendente.
6. TxDone, ACK recebido, timeout, erro ou aborto encerra a sessão. Não há
   retransmissão automática. DATA duplicada durante e após a resposta é
   classificada sem emitir outro ACK.

O codec rejeita comprimento inconsistente, tipo ou versão desconhecida. A
sessão rejeita peer, destino, tipo, CRC e identificação de ACK incompatíveis.
Uma confirmação não pode ser recebida antes do envio e TxDone da DATA.

## Perfis

Os perfis experimentais 2B.2M são separados dos perfis PING/PONG e dos perfis
normais:

- `sdkconfig.bench-node-a-data-ack.defaults`: NODE_A, ID 1.
- `sdkconfig.bench-node-b-data-ack.defaults`: NODE_B, ID 2.

Ambos selecionam `CONFIG_LTV_MANUAL_RF_PING` e
`CONFIG_LTV_MANUAL_DATA_ACK_SESSION`; o perfil normal segue com TX bloqueado.
Consulte o [resultado de software](BENCH_RA02_STAGE2B2M_SOFTWARE_VALIDATION.md)
e o [procedimento físico](BENCH_RA02_STAGE2B2M_PHYSICAL_PROCEDURE.md).

## Limitações

Não há número de mensagem persistente, armazenamento, autenticação,
criptografia, retries, descoberta, roteamento ou DTN. A sequência 1 e o
conteúdo fixo destinam-se somente à primeira sessão de bancada. A validação
host não demonstra recepção ou ACK físicos; a sessão física 2B.2M passou e está registrada no relatório físico e nos logs desta etapa.
