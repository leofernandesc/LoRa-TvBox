# LoRa-TvBox — plano de bancada RA-02 / SX1278

**Branch:** `feature/ra02-esp32-bench`  
**Objetivo:** desenvolver e verificar o transporte LoRa em hardware disponível sem alterar a arquitetura final Heltec V4/SX1262.  
**Estado atual:** 2B.2M e 2B.2N passaram em software e sessões físicas; 2B.2O passou em software e recuperação NVS física no NODE_A; 2B.2P passou em software/build, com inbox física do NODE_B ainda pendente. A 2B.2N demonstrou a fila volátil: NODE_A selecionou `(1,2)`, NODE_B validou DATA e enviou ACK, e NODE_A manteve a mensagem como `ACKED_VOLATILE`. O TX retornou a standby verificado antes de cada `TxDone`, e o serviço restaurou RX contínuo para aceitar sessões manuais. O aceite não exige standby terminal; registra-se expressamente que não houve readback final de `RegOpMode=0x89` após a consulta. Na 2B.2O, NODE_A recuperou três itens NVS após reset e ciclo normal de alimentação, com `next_sequence=4`, sem transmissão RF. A 2B.2P acrescenta uma inbox NVS separada no NODE_B e ACK_DURABLE tipo `0x05`, estritamente após commit; não houve gravação ou transmissão nessa etapa. Persistência física no receptor, cortes durante `nvs_commit`, brownout, endurance, alcance e EIRP não foram validados. O histórico inicial abaixo permanece registrado: na etapa 1, o DevKit V1 (NODE_B/ID 2) leu RegVersion=0x12; o WROOM-32D (NODE_A/ID 1) leu 0x00 nas duas sondagens iniciais e 0x12 após identificar um jumper queimado. Veja o [relatório da execução inicial](BENCH_RA02_RUN_2026-11-17.md), os [logs históricos](bench-runs/2026-11-17/), o [relatório físico DATA/ACK](BENCH_RA02_STAGE2B2M_PHYSICAL_RUN_2026-11-17.md) e o [relatório físico da fila](BENCH_RA02_STAGE2B2N_PHYSICAL_RUN_2026-11-18.md).

## Etapa 2A — SX1278 em LoRa standby, sem transmissão

Implementados, compilados e validados nos dois nós: entrada controlada em modo LoRa standby sem TX, escrita SPI de modo estritamente limitada, leitura de `RegOpMode`, `RegIrqFlags`, `RegDioMapping1` e amostragem de DIO0. Ambos os dispositivos reportaram `RegVersion=0x12` e `RegOpMode=0x89`. Ver [especificação da Etapa 2A](BENCH_RA02_STAGE2A.md), [relatório de execução](BENCH_RA02_STAGE2A_RUN_2026-11-17.md) e capturas em `docs/bench-runs/2026-11-17/`.

As **antenas padrão fornecidas com os RA-02** serão a referência inicial, conforme confirmação do responsável. A procedência não substitui a verificação da frequência nominal/conectores nem a revisão regulatória anterior a TX. As outras duas antenas permanecem sem modelo confirmado.

## Etapa 2B.1 — perfil de recepção LoRa (validada em 17/11/2026)

A Etapa 2B.1 foi compilada com ESP-IDF v5.5.6, gravada e observada nos dois nós. Ambos leram `RegVersion=0x12`, verificaram o perfil RX em 433,920 MHz, BW 125 kHz, SF7, CR4/5 e CRC, entraram em RX contínuo (`RegOpMode=0x8D`) e retornaram a standby (`0x89`). **Não há API TX nem escrita de potência de transmissão.** Os logs mostraram cinco amostras `IRQ=0x00, DIO0=0`; isso é somente observação de estado, não recepção validada de pacote. Veja a [especificação e resultado 2B.1](BENCH_RA02_STAGE2B1_RX.md), o [relatório de execução](BENCH_RA02_STAGE2B1_RUN_2026-11-17.md) e as [capturas seriais](bench-runs/2026-11-17/).

As duas antenas originais que vieram com os módulos RA-02 serão usadas nos testes, conforme confirmação do responsável. Ganho nominal e potência EIRP do conjunto ainda não foram medidos; a transmissão requer revisão das condições do Ato 14.448/2017 da Anatel, incluindo o limite de 10 mW EIRP para 433–435 MHz.

## Etapa 2B.2 — pré-TX

A [revisão de potência, antenas e condições regulatórias](BENCH_RA02_STAGE2B2_RF_GATE.md) continua aberta. O firmware padrão segue com TX bloqueado; a sessão 2B.2L usou imagem experimental opt-in, comandos manuais e uma tentativa por quadro sob autorização de uso na universidade informada pelo responsável. Esse ensaio curto não fecha o gate nem valida EIRP ou conformidade.

## Etapa 2B.2A — recepção de frames (sem TX)

O [incremento de firmware](BENCH_RA02_STAGE2B2A_LINK_RX.md) implementou leitura de IRQ/FIFO e extração de RSSI/SNR, além de codec experimental independente de hardware. Builds, gravações e janela RX de 10 segundos passaram nos dois nós; naquela execução ambos reportaram zero eventos e `radio_error=0`. A validação de FIFO e interpretação física, então pendentes, foram demonstradas mais tarde por quadros reais na 2B.2K e na sessão 2B.2L. Consulte o [relatório de execução 2B.2A](BENCH_RA02_STAGE2B2A_RUN_2026-11-17.md), os [logs](bench-runs/2026-11-17/) e o [relatório físico 2B.2L](BENCH_RA02_STAGE2B2L_FIRST_PHYSICAL_SESSION_2026-11-17.md).

A [revisão RF pré-TX](BENCH_RA02_STAGE2B2_RF_GATE.md) permanece aberta para a caracterização e os ensaios posteriores; o enlace curto 2B.2L foi realizado sob autorização universitária informada pelo responsável e não é evidência de conclusão desse gate.

## Etapa 2B.2B — preparação offline do enlace (sem TX RF)

O [plano dry-run](BENCH_RA02_STAGE2B2B_TX_DRYRUN.md) gera quadros PING experimentais **somente em memória**, com contagem e intervalo limitados, além de estimar tempo de ocupação do canal no perfil SF7/BW125. Em 17/11/2026, os cinco grupos de testes host, builds ESP-IDF separados, gravações e inicializações foram validados em NODE_A/WROOM-32D e NODE_B/DevKit V1. Ambos mostraram o plano de três quadros de 15 bytes, intervalo de 2000 ms e ToA estimado de 46336 µs por quadro, mas nenhum quadro foi transmitido. Os dois receptores completaram dez segundos em RX (`RegOpMode=0x8D`), com zero pacotes/eventos, e retornaram a standby. Veja o [relatório de execução](BENCH_RA02_STAGE2B2B_RUN_2026-11-17.md) e os [logs NODE_A e NODE_B](bench-runs/2026-11-17/). A validação do receptor não exercitou leitura de FIFO com pacote real. A [liberação RF pré-TX](BENCH_RA02_STAGE2B2_RF_GATE.md) continua obrigatória.

## Etapa 2B.2C — staging de FIFO TX (sem emissão)

A [Etapa 2B.2C](BENCH_RA02_STAGE2B2C_TX_FIFO_STAGING.md) adicionou escrita SPI limitada de 15 bytes à FIFO TX em standby, com readback e retorno seguro; os dois módulos passaram essa validação física em 17/11/2026 sem emissão RF. A etapa comprovou staging da FIFO, não transmissão. O [gate RF](BENCH_RA02_STAGE2B2_RF_GATE.md) permaneceu aberto.

## Etapa 2B.2D — controlador de sessão TX, simulação host somente

O staging FIFO em 2B.2C foi validado nos dois RA-02 em 17/11/2026 (15 bytes, readback PASS, standby 0x89). O [controlador TX](BENCH_RA02_STAGE2B2D_TX_FSM.md) implementa uma FSM de sessão (TxDone simulado, timeout, gaps e aborto) independente do hardware. Em 17/11/2026, sete grupos host passaram; ambos os perfis ESP-IDF foram compilados e gravados. Os dois logs confirmaram `planned=3 issued=0 completed=0`, RX por dez segundos, retorno a standby e FIFO de 15 bytes lida de volta. **A simulação só é armável nos testes nativos**; no firmware a FSM fica LOCKED, sem código de armamento ou transmissão. Nenhum pacote real foi recebido e não houve TX ou teste de enlace. Consulte o [relatório](BENCH_RA02_STAGE2B2D_RUN_2026-11-17.md) e os [logs NODE_A/NODE_B](bench-runs/2026-11-17/). A [revisão RF](BENCH_RA02_STAGE2B2_RF_GATE.md) continua aberta.

## Etapa 2B.2E — pré-TX baseado em evidência (sem RF)

O [novo verificador de pré-TX](BENCH_RA02_STAGE2B2E_RF_PREFLIGHT.md) exige dados documentados de potência, antena, emissões, fonte e condições regulatórias, além de uma conta conservadora de EIRP com incerteza. O firmware sempre mantém a evidência zerada e **deve registrar `RF PREFLIGHT BLOCKED`**; nenhuma condição do resultado habilita PA ou modo TX. A validação host e os builds ESP-IDF passaram; hardware desta revisão NÃO TESTADO. Consulte também o [gate RF](BENCH_RA02_STAGE2B2_RF_GATE.md), que permanece aberto.

## Etapa 2B.2L — sessão PING/PONG controlada

A sessão usa o codec e o driver RA-02 existentes: NODE_B só responde depois de `ARM`; NODE_A envia um PING após `START`; o PONG ecoa o nonce de 32 bits. Há no máximo uma tentativa por nó, sem retry, e ambos encerram em sucesso, timeout, erro ou aborto. Em 17/11/2026, testes host, ASan/UBSan, builds independentes e auditorias ELF passaram; depois, a imagem manual foi gravada nos dois nós e uma sessão física concluiu PING A→B e PONG B→A, com CRC, peer, sequência e nonce válidos, `TxDone` nos transmissores e retorno a standby. As imagens normais permanecem com TX bloqueado. Veja o [relatório de software](BENCH_RA02_STAGE2B2L_SOFTWARE_VALIDATION.md), o [procedimento](BENCH_RA02_STAGE2B2L_SESSION_PROCEDURE.md) e o [relatório físico e logs](BENCH_RA02_STAGE2B2L_FIRST_PHYSICAL_SESSION_2026-11-17.md).

## Etapa 2B.2M — mensagem DATA com ACK explícito

O codec e a FSM compartilhados suportam um quadro DATA para conteúdo de aplicação e ACK que referencia exatamente `(origin_node_id, sequence)`. Em 17/11/2026, os testes host, ASan/UBSan, builds ESP-IDF v5.5.6 e auditorias dos perfis padrão passaram. Depois, ambos os RA-02 passaram uma sessão física: NODE_A enviou DATA `(1,1)` com `LTV2B2M:HELLO`; NODE_B validou o conteúdo e respondeu com ACK; NODE_A validou a referência do ACK. TxDone/RxDone e CRC foram observados nos logs, com uma tentativa por nó, sem retry. O ACK significa validação em RAM, não persistência, e o teste curto não mede alcance ou EIRP. Consulte a [especificação](BENCH_RA02_STAGE2B2M_DATA_ACK.md), o [relatório de software](BENCH_RA02_STAGE2B2M_SOFTWARE_VALIDATION.md), o [relatório físico e logs](BENCH_RA02_STAGE2B2M_PHYSICAL_RUN_2026-11-17.md) e o [procedimento repetível](BENCH_RA02_STAGE2B2M_PHYSICAL_PROCEDURE.md).

## Etapa 2B.2N — fila local de mensagens em RAM (PASS funcional em hardware)

A fila `dtn_queue` mantém até quatro mensagens experimentais com sequência local, destino, conteúdo limitado pelo codec DATA e estados `PENDING`, `IN_FLIGHT`, `ACKED_VOLATILE` ou `FAILED`. A sessão física `(1,2)` passou: NODE_A enviou a segunda mensagem, NODE_B validou e respondeu, e NODE_A reteve a mensagem como `ACKED_VOLATILE`; houve dois eventos físicos `TxDone`, sem retry. O serviço voltou a RX contínuo após cada TX; **não houve readback terminal de `RegOpMode=0x89` depois das consultas**, e o critério foi corrigido para permitir RX como estado ocioso. A fila era volátil nesta etapa. Consulte [especificação e procedimento](BENCH_RA02_STAGE2B2N_QUEUE.md), [software](BENCH_RA02_STAGE2B2N_SOFTWARE_VALIDATION.md) e [resultado físico/logs](BENCH_RA02_STAGE2B2N_PHYSICAL_RUN_2026-11-18.md).

## Etapa 2B.2O — persistência local em NVS (PASS software/build e recuperação física NODE_A)

A camada `dtn_queue_persistence` serializa snapshots versionados independentes de ABI e usa a interface `load/save`; `dtn_queue_nvs` implementa o backend NVS do ESP-IDF 5.5.6. O decoder aceita snapshots v1 criados na 2B.2O; após mutação confirmada, grava v2. `ADD`, estados de envio/resultado e `DROP` só são refletidos em RAM após `nvs_commit`. `IN_FLIGHT` recuperado vira `FAILED` sem reenvio; estado inválido bloqueia a fila sem apagar NVS. `ACKED_VOLATILE` continua significando validação pelo peer em RAM e permanece até remoção explícita. NODE_A recuperou os IDs `(1,1)`–`(1,3)` após reset e ciclo normal de alimentação, com `next_sequence=4`, sem TX. Consulte [formato/procedimento](BENCH_RA02_STAGE2B2O_PERSISTENT_QUEUE.md), [validação de software](BENCH_RA02_STAGE2B2O_SOFTWARE_VALIDATION.md), [review de engenharia](BENCH_RA02_STAGE2B2O_ENGINEERING_REVIEW.md) e [validação física](BENCH_RA02_STAGE2B2O_PHYSICAL_VALIDATION_2026-11-18.md).

## Etapa 2B.2P — inbox persistente no NODE_B e ACK_DURABLE (software validado)

O NODE_B mantém uma inbox de até quatro itens em `ltv_inbox/snapshot`, separada de sua fila local. Após `ARM`, uma DATA válida é importada e seu snapshot é confirmado com `nvs_commit`; somente depois a sessão permite um ACK_DURABLE do tipo experimental `0x05`. O ACK volátil existente (`0x04`) conserva sua semântica. Duplicata com ID/conteúdo idênticos pode ser confirmada de novo em sessão manual sem nova entrada; conflito de conteúdo, falha NVS ou timeout não produz ACK positivo. NODE_A registra `ACKED_DURABLE` e retém sua cópia até `DROP`. Host, ASan/UBSan, quatro builds e quatro auditorias ELF passaram; ainda não houve validação física da inbox ou do ACK durável. Consulte [contrato e procedimento futuro](BENCH_RA02_STAGE2B2P_PERSISTENT_RECEIVER_INBOX.md) e [relatório de software](BENCH_RA02_STAGE2B2P_SOFTWARE_VALIDATION.md).

## Hardware e conexões propostas

| Função | Nó A | Nó B |
|---|---|---|
| Controlador | ESP32-WROOM-32D | ESP32 DevKit V1 |
| Rádio | Ai-Thinker RA-02 / SX1278 | Ai-Thinker RA-02 / SX1278 |
| Alimentação | RA-02 VCC → 3V3 estável | RA-02 VCC → 3V3 estável |
| Terra | RA-02 GND → GND comum | RA-02 GND → GND comum |
| SCK | GPIO18 | GPIO18 |
| MISO | GPIO19 | GPIO19 |
| MOSI | GPIO23 | GPIO23 |
| NSS / CS | GPIO27 | GPIO27 |
| RESET | GPIO14 | GPIO14 |
| DIO0 (futuro RX) | GPIO26 | GPIO26 |

**Atenção:** são ligações de bancada propostas, não pinagem nativa fixa do módulo ESP32. Verificar rótulos dos pinos físicos em **cada uma** das duas placas. Não conectar 5 V aos pinos VCC ou de sinal do RA-02; utilizar fios curtos, terra comum e fonte 3,3 V estável com margem para picos de corrente. Não presumir que a alimentação 3V3 da placa atenderá às correntes de TX até verificá-la. Não usar a antena Ziisor 860–960 MHz no RA-02, pois este opera em 410–525 MHz. A identificação das quatro antenas disponíveis está pendente.

## Sequência das entregas

| Etapa | Implementação | Critério de aceite |
|---|---|---|
| 1 — Fundação | Projeto ESP-IDF `esp32`, GPIOs configuráveis, SPI modo 0 / 1 MHz, reset e leitura `RegVersion` | Host PASS; DevKit `0x12`; WROOM: `0x00` inicialmente e `0x12` no reteste após identificar jumper queimado |
| 2 — Comunicação física | 2B.1 RX-only; 2B.2A RX/codec; 2B.2K enlace one-shot; 2B.2L sessão PING/PONG | RX, leitura de frames reais e uma sessão física bidirecional PING/PONG passaram na bancada; caracterização RF e validação regulatória continuam fora do escopo |
| 3 — Descoberta | Beacons, papel e identificação, sessão única, backoff | Encontrar vizinho e alternar turnos |
| 4 — DTN | Modelo de registros, ordenação recente→antigo, buffer e mock de datalogger | Duplicatas, snapshots e interrupções testados |
| 5 — Gateway | Confirmação somente após persistência e autenticação; integração TV Box a seguir | Nenhuma exclusão indevida, retomada após falhas |

**Limites da etapa 1:** apenas leitura de registrador via SPI; não configura banda, antena, potência ou TX. `RegVersion=0x12` confirma uma resposta coerente com a família SX127x, mas não prova alcance, integridade do RF ou funcionamento da antena.

## Compilação e verificação da etapa 1

Use ESP-IDF **v5.5.6** e os perfis versionados `sdkconfig.bench-node-a.defaults` e `sdkconfig.bench-node-b.defaults`. Eles evitam compartilhar `sdkconfig` entre papéis e registram os GPIOs desta bancada, SPI a 1 MHz e flash de 4 MB (capacidade verificada nas duas placas):

```bash
export IDF_PATH="$HOME/.espressif/v5.5.6/esp-idf"
export IDF_TOOLS_PATH="$HOME/.espressif/lora-v5.5.6"
source "$IDF_PATH/export.sh"
idf.py --version
./tools/test_host.sh

mkdir -p build/ra02-node-a build/ra02-node-b
SDKCONFIG="$PWD/build/ra02-node-a/sdkconfig" \
SDKCONFIG_DEFAULTS="$PWD/sdkconfig.bench-node-a.defaults" IDF_TARGET=esp32 \
  idf.py -B build/ra02-node-a -D "SDKCONFIG=$PWD/build/ra02-node-a/sdkconfig" \
  -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-a.defaults" -D IDF_TARGET=esp32 build
SDKCONFIG="$PWD/build/ra02-node-b/sdkconfig" \
SDKCONFIG_DEFAULTS="$PWD/sdkconfig.bench-node-b.defaults" IDF_TARGET=esp32 \
  idf.py -B build/ra02-node-b -D "SDKCONFIG=$PWD/build/ra02-node-b/sdkconfig" \
  -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-b.defaults" -D IDF_TARGET=esp32 build

# Substitua pela porta identificada da placa; não escolha ttyUSBx por suposição.
idf.py -B build/ra02-node-b -p PORTA_DEVKIT -b 115200 flash
idf.py -B build/ra02-node-b -p PORTA_DEVKIT -b 115200 monitor
```

Também é possível selecionar as mesmas opções por `menuconfig`, mas deve-se manter um diretório de build e um `sdkconfig` separado por placa. Em Linux, prefira `/dev/serial/by-path/`; adaptadores com IDs USB duplicados podem tornar `/dev/serial/by-id/` ambíguo. Confirme a placa e a porta antes da gravação.

Teste host independente do SDK:

```bash
./tools/test_host.sh
```

Logs esperados: `TX DISABLED` seguido por `RegVersion(0x42)=0x12` em caso de SPI funcional. `0x00`, `0xFF` ou outro valor resulta em falha explícita. Não executar transmissão RF antes de verificar antenas, conectores, faixa permitida e potência de acordo com regulamentação brasileira e ambiente de ensaio.

## Execução física de 17/11/2026

- NODE_B/ID 2 no ESP32 DevKit V1: gravação e boot concluídos; RA-02 respondeu `0x12`.
- NODE_A/ID 1 no ESP32-WROOM-32D: nas duas sondagens iniciais o RA-02 respondeu `0x00`. No reteste posterior, após o usuário identificar um jumper queimado, `RegVersion` respondeu `0x12`; veja a captura adicional no relatório. O histórico inicial permanece preservado nos logs originais.
- TX permaneceu desabilitado nos dois firmwares. Não houve ensaio de comunicação RF entre os nós.
- [Relatório com ambiente, comandos e limites](BENCH_RA02_RUN_2026-11-17.md); [capturas de inicialização](bench-runs/2026-11-17/).

## Referências técnicas

- [Ai-Thinker RA-02 / SX1278 — documentação do fabricante](https://docs.ai-thinker.com/en/Ra-02/index.html)
- [Semtech SX1276/77/78/79 — datasheet (RegVersion em 0x42, reset 0x12)](https://media.digikey.com/pdf/Data%20Sheets/Semtech%20PDFs/SX1276-79_DS_Rev3.PDF)
- [ESP-IDF 5.5.6 / ESP32 — SPI Master](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/peripherals/spi_master.html)

## Integração offline após 2B.2E

[Transporte host simulado](LINK_TRANSPORT.md) reutiliza codec, plano, FSM e tracker.
A→B e B→A e falhas determinísticas passaram em software, inclusive ASan/UBSan.
[Relatório autônomo](BENCH_OFFLINE_RUN_2026-11-17.md). Não houve flash, PA, TX físico
ou validação de recepção real nesta execução. O [primeiro PING](FIRST_RF_PING_PROCEDURE.md)
é roteiro futuro condicionado ao gate RF e à presença/autorização do responsável.
