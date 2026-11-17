# Etapa 2B.2C — execução física em 17/11/2026

Base: `f8c961e6511f5a17ff8b6e660a68c44d0cff5db7`, branch `feature/ra02-esp32-bench`.

## Ambiente e testes

ESP-IDF v5.5.6 em `$HOME/.espressif/v5.5.6/esp-idf`, ferramentas em `$HOME/.espressif/lora-v5.5.6`. Target `esp32`, flash 4 MB, NODE_A/ID 1 e NODE_B/ID 2 confirmados nos sdkconfig gerados. Nenhuma reinstalação do SDK.

`./tools/test_host.sh`: **6/6 PASS**: enquadramento SPI/modos seguros; perfil RX/registradores permitidos; codec e sequência; classificação IRQ/CRC e RSSI/SNR; plano offline/airtime/vetores PING; staging FIFO/guardas/bursts/limites.

Os dois builds passaram, sem correções de código, com defaults `sdkconfig.bench-node-a.defaults` e `sdkconfig.bench-node-b.defaults`. Diretórios independentes: `build/stage2b2c-node-a` e `build/stage2b2c-node-b`, cada qual com seu sdkconfig. Ambos produziram binário de 204272 bytes.

## Auditoria

`ra02_radio_stage_tx_fifo()` recusa RX ativo, ausência de standby, repetição e comprimento fora de 11–43 bytes. Confere RegOpMode antes de escrever; configura base/ponteiro 0x80; usa bursts limitados a 16 bytes úteis; reposiciona o ponteiro, lê e compara cada byte. Só então escreve/compara RegPayloadLength e confere standby novamente. Divergências de configuração, FIFO ou modo retornam erro explícito. A aplicação chama staging somente após interromper RX com sucesso. Não há configuração de PA nem modo TX; o intervalo do plano não agenda emissão. API SPI conferida também no SDK instalado.

## Gravações e capturas

Caminhos físicos reconferidos antes de gravar: WROOM/NODE_A em `/dev/serial/by-path/pci-0000:00:14.0-usb-0:4:1.0-port0` (ttyUSB1); DevKit/NODE_B em `pci-0000:00:14.0-usb-0:1:1.0-port0` (ttyUSB0). Ambos os flashes a 115200 baud passaram com verificação de hashes. Não foi executado erase_flash nem alteração de eFuse.

Após cada flash, captura serial a 115200 baud durante 15 segundos, após reset via RTS. Logs do boot e da aplicação:

- [NODE_A](bench-runs/2026-11-17/monitor-node-a-stage2b2c.log)
- [NODE_B](bench-runs/2026-11-17/monitor-node-b-stage2b2c.log)

| Verificação | NODE_A | NODE_B |
|---|---|---|
| RegVersion | 0x12 | 0x12 |
| Standby inicial | 0x89 | 0x89 |
| RX contínuo | 0x8D | 0x8D |
| Janela RX | 10 segundos | 10 segundos |
| RX interrompido / standby restaurado | PASS | PASS |
| FIFO escrita e comparada | 15 bytes, PASS | 15 bytes, PASS |
| Standby após staging | 0x89 | 0x89 |

Ambos imprimiram `RF TX DISABLED`, `TX LOCKED (DRY RUN)` e `TX FIFO STAGED (NO RF): bytes=15 readback=PASS standby=0x89`. Plano: três quadros de 15 bytes, intervalo de 2000 ms, airtime estimado de 46336 µs/quadro. Todos os contadores RX ficaram em zero, inclusive radio_error. A aplicação retornou normalmente. Não houve falha ou correção necessária.

## Resultado e limites

- Staging da FIFO TX: **VALIDADO nos dois rádios**.
- Leitura e comparação física dos 15 bytes por SPI: **VALIDADA**.
- Standby preservado: **SIM**, readback final 0x89.
- Transmissão RF executada: **NÃO**. Nenhum comando TX ou configuração de PA; não houve medição independente de espectro.
- Recepção real de pacote LoRa: **NÃO TESTADA**; a escrita/leitura local da FIFO não valida a FIFO RX acionada por um quadro recebido.

`.config/`, stash preexistente e main preservados. Publicação restrita à branch de bancada. Somente documentação e logs foram alterados nesta validação.
