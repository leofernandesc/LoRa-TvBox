# Etapa 2B.2J — diagnóstico SPI do NODE_B

A [2B.2I](BENCH_RA02_STAGE2B2I_FIRST_PHYSICAL_PING.md) registrou uma leitura
`RegIrqFlags=0x9e` durante RX e, em dois boots seguintes, `RegVersion=0x00`.
Nenhum comando de transmissão foi enviado. Na 2B.2J, o responsável mediu
3,3 V no RA-02 do NODE_B e informou que a alimentação estava normal.
A montagem, os rádios e as conexões foram mantidos.

## Método

`CONFIG_LTV_SPI_DIAGNOSTIC` seleciona uma aplicação de leitura. Fica
desligado por padrão e é incompatível com o perfil que aceita o comando
manual `PING`. Não escreve registradores do SX1278, não carrega a FIFO
e não entra em TX ou RX. Para uma montagem sem resposta, as amostras
continuam após `RegVersion` inválido. O probe das outras imagens mantém
sua verificação original.

O diagnóstico usa SPI2, modo 0, NSS do controlador e dois bytes por
transação síncrona, como o probe existente. Lê `RegVersion` (0x42),
`RegOpMode` (0x01), `RegFrfMsb/Mid/Lsb` (0x06–0x08) e `RegOcp` (0x0b).
A assinatura de referência após reset é `12 09 6c 80 00 2b` no SX1278 de baixa frequência. As leituras
anteriores ao reset são registradas separadamente, pois o rádio pode
reter a configuração anterior ao reset do ESP32.

O comparativo inclui reset com nível alto dirigido e com pino liberado,
buffers separados e inline, 1 MHz e 100 kHz, e polarização interna de
MISO para cima e para baixo em fases curtas. O log mede o intervalo do
pino RESET até a primeira transação e registra os valores recebidos,
erros de API e contagens por fase. As polarizações são removidas ao final.
A janela final dura cerca de 180 s a 1 MHz com MISO sem polarização interna.

O datasheet pede pulso baixo de 100 µs seguido de liberação e espera de
5 ms. No firmware original a espera após dirigir alto é de um tick
nominal de 10 ms, cuja duração efetiva depende da fase do tick. O
diagnóstico mede essa duração e também testa liberação em alta impedância
com espera de pelo menos um tick completo. A comparação é de software e
não verifica a forma de onda nos pinos. [Semtech Rev. 7, pp. 90 e 117](https://cdn.sparkfun.com/assets/7/7/3/2/2/SX1276_Datasheet.pdf).
[ESP-IDF v5.5.6, SPI Master para ESP32](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/peripherals/spi_master.html).

Com ESP-IDF v5.5.6 ativado, em um diretório separado, a composição para B é:

```bash
idf.py -B build/stage2b2j-node-b \
  -D "SDKCONFIG=$PWD/build/stage2b2j-node-b/sdkconfig" \
  -D "SDKCONFIG_DEFAULTS=$PWD/sdkconfig.bench-node-b.defaults;$PWD/sdkconfig.bench-spi-diagnostic.defaults" \
  -D IDF_TARGET=esp32 build
python3 tools/audit_firmware.py build/stage2b2j-node-b xtensa-esp32-elf-nm
```

Para o controle A, trocar o diretório e os defaults para NODE_A. A
auditoria exige a presença do diagnóstico e a ausência de símbolos de
TX manual, probe de produção, RX, staging e simulação.

## Resultados de SPI em 17/11/2026

Base `9a44d9c` com os novos arquivos 2B.2J no checkout. Builds ESP32,
flash 4 MB, via ESP-IDF v5.5.6. Esptool verificou os hashes das regiões
gravadas de ambos os ESP32-D0WD-V3 rev. 3.1, às 18:15 (UTC−04).
NODE_A em `usb-0:4` e NODE_B em `usb-0:1`. Reset da captura às 18:16:00.

| Fase | NODE_A com `0x12` | NODE_B com `0x12` |
|---|---:|---:|
| Antes do reset controlado do rádio | 20/20 | 20/20 |
| Reset com saída alta, 1 MHz | 100/100 | 100/100 |
| Buffer inline, 1 MHz | 100/100 | 100/100 |
| Buffer separado, 100 kHz | 100/100 | 100/100 |
| Reset liberado, 1 MHz | 100/100 | 100/100 |
| MISO com pull-up, 1 MHz | 20/20 | 20/20 |
| MISO com pull-down, 1 MHz | 20/20 | 20/20 |
| Observação a 1 MHz, 179,990 s | 1.800/1.800 | 1.800/1.800 |
| Total | 2.260/2.260 | 2.260/2.260 |

Nenhum erro de API SPI ou valor inesperado de `RegVersion` nos dois
nós. Os vetores impressos após reset mostram `12 09 6c 80 00 2b`.
Antes do reset, NODE_A ainda reportava standby LoRa (`0x89`) e
`FRF=0x6c7ae1`, evidência de que a sequência de teste levou o rádio A
de volta aos valores de reset. NODE_B já reportava standby FSK (`0x09`)
e os valores de reset. No NODE_B, a
primeira leitura ocorreu 9.997 µs após o reset dirigido e 19.999 µs
após a liberação. O reset, a mudança de clock, o buffer inline e os
pulls não ofereceram vantagem observável porque o rádio respondeu
desde a primeira fase. O caso `0x00` da 2B.2I não foi reproduzido.

Durante a captura, o comparador de assinatura exata ainda usava
`RegOpMode=0x01`, conforme o resumo de registradores do datasheet.
O mapa detalhado mostra `LowFrequencyModeOn=1` no reset, em conjunto
com o modo standby `001`, portanto a leitura `0x09` está coerente.
O contador cru `reset_defaults=0` reflete essa diferença de referência.
Corrigi apenas a constante de comparação após a captura, compilei e
auditei novamente as duas imagens de leitura. Os logs abaixo
permanecem como capturados. [Semtech Rev. 7, pp. 90, 93 e 106](https://cdn.sparkfun.com/assets/7/7/3/2/2/SX1276_Datasheet.pdf).

| Nó | ELF anunciado no boot | SHA-256 da aplicação de diagnóstico gravada |
|---|---|---|
| NODE_A | `c2f47405f…` | `4a4c844a8b6219365a3b2ad15ac44a076c1b722a3455adba0af2f55a9bbbeef5` |
| NODE_B | `7f0de1dfc…` | `dad26771183b6bbeccbc0e8033dbdd94b66d23a31ef3daf4a59c11195ed37cb2` |

[Captura de SPI NODE_A](bench-runs/2026-11-17/2b2j/node-a-spi.log) ·
[Captura de SPI NODE_B](bench-runs/2026-11-17/2b2j/node-b-spi.log)

## Repetição em LoRa RX, com TX bloqueado

O perfil de bancada padrão conserva 10 segundos de RX. Para repetir a
janela em que foi observada a IRQ inválida, combinar
`sdkconfig.bench-node-b.defaults` e `sdkconfig.bench-rx-soak.defaults`
no argumento `SDKCONFIG_DEFAULTS`, com saída e sdkconfig em
`build/stage2b2j-rx-b`. O perfil usa o mesmo driver e as mesmas
verificações de erro do RX normal, com janela de 180 segundos.

Esptool verificou os hashes da gravação. A aplicação foi resetada às
18:19:47, com ELF `ab4719009…` no boot. O SHA-256 da aplicação é
`770d599724b1c72472ef459f3804e66eb13aea19cd57469f9d5d50ddf65fd60d`.
O probe retornou `0x12`, standby LoRa `0x89` e RX contínuo `0x8d`.
[Captura RX NODE_B](bench-runs/2026-11-17/2b2j/node-b-rx-180s.log).

Às 18:22:47, o NODE_B completou a janela sem a IRQ inesperada e sem
erro de rádio. O retorno a standby `0x89` e o readback dos 15 bytes no
staging passaram. O resumo RX teve zero quadros aceitos, duplicatas,
CRC inválidos, tamanhos inválidos, malformados, peers inesperados,
timeouts e erros de rádio. Nenhum comando TX foi enviado e nenhum
quadro real foi recebido.

## Validação e conclusão

- Suíte host normal e ASan/UBSan: 14/14 grupos em cada.
- Dois builds de diagnóstico, dois builds normais e dois builds manuais
  com seus ELFs auditados. Build e auditoria do perfil RX de 180 s
  também passaram. Um diretório antigo de build ainda não incluía o
  símbolo novo de duração de RX. `idf.py reconfigure build` regenerou
  a configuração e os perfis normais confirmaram o padrão de 10 s.
- O NODE_A ficou com o firmware de leitura. O NODE_B ficou com o
  firmware RX de 180 s e TX bloqueado.

**Recuperação observada e estável nas janelas testadas. Causa da
intermitência não isolada.** A evidência é compatível com uma resposta
SPI intermitente no NODE_B, mas não individualiza RESET, NSS, SCK,
MOSI, MISO ou o estado interno do SX1278. O retorno espontâneo antes
do primeiro reset controlado impede atribuir a recuperação a uma
mudança específica. O driver normal mantém a checagem de versão,
a proteção contra IRQ de TX em RX e seus parâmetros originais.

Os dois perfis manuais foram recompilados e o
[roteiro do primeiro PING](FIRST_PHYSICAL_PING_MANUAL.md) foi atualizado
com os critérios de CRC e payload. O teste físico A→B/B→A aguarda
confirmação das condições de RF. O ensaio atual termina em standby,
com o bloqueio de TX preservado.
