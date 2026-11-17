# Etapa 2A — SX1278 em LoRa standby, sem transmissão

**Branch:** `feature/ra02-esp32-bench`  
**Hardware:** NODE_A/ESP32-WROOM-32D e NODE_B/ESP32 DevKit V1; cada um com um RA-02/SX1278.  
**Estado:** código publicado para validação ESP-IDF e bancada. Os logs históricos da etapa 1 (RegVersion=0x12 em ambos os módulos) permanecem preservados.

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

## Validação realizada nesta entrega

- Teste host da montagem SPI, versão esperada `0x12`, whitelist estrita das três únicas escritas em `RegOpMode` e detecção de respostas de modo incoerentes: **PASS**.
- Verificação sintática do driver por GCC com cabeçalhos simulados do ESP-IDF: **PASS**, não equivalente a build do SDK.
- **Não foi executada compilação real com ESP-IDF v5.5.6 nem gravação em hardware neste ambiente.**

## Validação solicitada ao Codex

1. Sincronizar esta branch sem sobrescrever alterações locais.
2. Ativar a instalação já existente do ESP-IDF v5.5.6, target `esp32`, preservando os SDKs atuais.
3. Executar `./tools/test_host.sh` e `idf.py build` com os dois perfis versionados `sdkconfig.bench-node-a.defaults` e `sdkconfig.bench-node-b.defaults`, mantendo `sdkconfig` e builds separados.
4. Após sucesso do build e identificação **inequívoca** das duas portas USB, gravar NODE_A no WROOM e NODE_B no DevKit, conforme autorização.
5. No monitor serial, buscar os logs:
   - `RA-02 SPI probe OK: RegVersion(0x42)=0x12`
   - `LoRa standby OK: RegOpMode(0x01)=0x89`
   - `Read-only status: IRQ=... DIO_MAPPING1=... DIO0=...`
   - `TX DISABLED`.
6. Registrar resultados completos no diretório `docs/bench-runs/` e um relatório de execução datado. Se houver correções necessárias de código, publicar um único commit na branch e comunicar arquivos, logs e revisão.
7. Não habilitar transmissão ou alterar frequência/potência nesta validação.

## Antenas e RF

O responsável confirmou que as duas antenas padrão utilizadas vieram com os RA-02 e serão usadas como referência de bancada. O modelo e a faixa exata gravada nelas não foram medidos aqui; as outras antenas permanecem não identificadas. Verificar compatibilidade RF e regras brasileiras antes de transmitir.

**Fontes técnicas:** [Semtech SX1276/77/78/79, registradores e modos](https://core-electronics.com.au/attachments/localcontent/SX1276_Datasheet_52573f9f913.pdf); [Espressif ESP-IDF v5.5.6 SPI Master](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/peripherals/spi_master.html).
