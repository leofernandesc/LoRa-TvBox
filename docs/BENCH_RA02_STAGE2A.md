# Etapa 2A — SX1278 em LoRa standby, sem transmissão

**Branch:** `feature/ra02-esp32-bench`  
**Hardware:** NODE_A/ESP32-WROOM-32D e NODE_B/ESP32 DevKit V1; cada um com um RA-02/SX1278.  
**Estado:** compilada e validada em bancada nos dois nós em 17/11/2026. Ambos os RA-02 responderam `RegVersion=0x12` e permaneceram em LoRa standby (`RegOpMode=0x89`), sem transmissão. Os logs históricos da etapa 1 permanecem preservados. Consulte o [relatório da execução](BENCH_RA02_STAGE2A_RUN_2026-11-17.md).

## Escopo de software

- Preserve o probe SPI `RegVersion(0x42)=0x12`.
- Acrescente leitura/escrita SPI de registradores por frames de 16 bits (somente a função privada e validada permite escritas).
- Para trocar FSK por LoRa, respeite a exigência do SX127x de entrar antes em **SLEEP**:
  1. Confirmar que o rádio acabou de sair do reset em FSK standby.
  2. Escrever `RegOpMode=0x08` (FSK sleep, banda baixa).
  3. Escrever `RegOpMode=0x88` (LoRa sleep, banda baixa).
  4. Escrever `RegOpMode=0x89` (LoRa standby, banda baixa).
  5. Ler e comparar os bits de modo após cada passo; rejeitar discrepâncias.
- `RegOpMode=0x89` é o resultado esperado em standby; RX, TX, FSTX e CAD não são habilitados.
- Faça leitura **somente consultiva** de `RegIrqFlags=0x12`, `RegDioMapping1=0x40` e nível lógico do pino DIO0. Não instale ISR nem interprete esses campos como pacote recebido.
- A aplicação finaliza o diagnóstico e libera o SPI; o transceptor permanece em standby, sem transmissão.
- Não há perfil de frequência, potência, ganho, SF, BW, CR, preâmbulo, CRC, FIFO TX/RX nem troca de pacotes.

## Validação de software e hardware

- `./tools/test_host.sh`: **PASS** para frames SPI, versão esperada `0x12` e política fail-closed de transição para LoRa standby.
- Builds separados NODE_A e NODE_B com ESP-IDF v5.5.6, target `esp32` e flash configurada em 4 MB: **PASS**.
- Gravação verificada por hash nos ESP32-WROOM-32D (NODE_A/1) e DevKit V1 (NODE_B/2): **PASS**.
- Os dois monitores reportaram `RegVersion=0x12`, `RegOpMode=0x89` e `TX DISABLED`.
- `IRQ`, `DIO_MAPPING1` e `DIO0` foram lidos apenas como observações; não são evidência de recepção de pacote.

Os logs seriais e detalhes de ambiente, build, portas e gravação estão no [relatório de execução da Etapa 2A](BENCH_RA02_STAGE2A_RUN_2026-11-17.md). Essa validação não inclui transmissão, recepção, alcance ou medição de emissões RF.

## Limites mantidos

Não foram configurados frequência, potência, PA, RX, TX, CAD ou parâmetros LoRa. O teste confirma o probe SPI e a entrada em standby; não valida antenas, enlace, alcance, interoperabilidade ou conformidade regulatória.

## Antenas e RF

O responsável confirmou que as duas antenas padrão utilizadas vieram com os RA-02 e serão usadas como referência de bancada. O modelo e a faixa exata gravada nelas não foram medidos aqui; as outras antenas permanecem não identificadas. Verificar compatibilidade RF e regras brasileiras antes de transmitir.

**Fontes técnicas:** [Semtech SX1276/77/78/79, registradores e modos](https://core-electronics.com.au/attachments/localcontent/SX1276_Datasheet_52573f9f913.pdf); [Espressif ESP-IDF v5.5.6 SPI Master](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/peripherals/spi_master.html).
