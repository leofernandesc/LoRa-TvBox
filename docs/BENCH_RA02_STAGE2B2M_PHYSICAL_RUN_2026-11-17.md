# Etapa 2B.2M — primeira transferência DATA/ACK em hardware

**Resultado: PASS físico bidirecional controlado (DATA A→B, ACK B→A).**

**Data:** 17/11/2026. Captura concluída às 23:42, horário de Manaus (UTC−04:00).

**Firmware:** build do commit `64988b52c1a45afb735262131eab1367ecf4ecdd`, ESP-IDF v5.5.6, target ESP32, flash 4 MB.

## Configuração e gravação

| Nó | Placa / rádio | ID | Caminho físico | Imagem DATA/ACK SHA-256 | Gravação |
|---|---|---:|---|---|---|
| NODE_A | ESP32-WROOM-32D / RA-02 SX1278 | 1 | `usb-0:4` (`ttyUSB1` nesta execução) | `e81886128e7954323dc2010fb82bd0f20bce22d72e0ed9197707485186ba3629` | PASS; esptool verificou os dados gravados |
| NODE_B | ESP32 DevKit V1 / RA-02 SX1278 | 2 | `usb-0:1` (`ttyUSB0` nesta execução) | `be0ad0819c93c40181056465369c210bea03ce56e6d2f3622bc92ecbd44c2f8b` | PASS; esptool verificou os dados gravados |

Os dois chips foram identificados como ESP32-D0WD-V3, revisão v3.1. O perfil
configurado foi 433,920 MHz, BW125 kHz, SF7, CR4/5 e CRC habilitado; o log de
inicialização confirma frequência 433920000 Hz, `RegVersion=0x12`, standby
`0x89` e entrada em RX contínuo. O TX manual estava habilitado somente nas
imagens experimentais, sem envio automático no boot. A potência nominal do
driver permanece +2 dBm em PA_BOOST; não foi medida potência conduzida ou EIRP.

As gravações foram feitas com `idf.py flash` nos perfis corretos. O esptool
apagou apenas os intervalos da imagem, bootloader e tabela de partições
informados pelo comando e reportou `Hash of data verified`; não foi usado
`erase_flash` e não houve alteração de eFuses.

## Sessão física

1. NODE_B recebeu o comando manual `ARM` e ficou autorizado a responder uma
   DATA válida.
2. NODE_A recebeu `START`, preparou uma única DATA de 26 bytes: origem 1,
   destino 2, sequência 1, conteúdo de 13 bytes `LTV2B2M:HELLO`.
3. NODE_A registrou staging/readback de 26 bytes e `PHYSICAL TxDone: DATA`.
4. NODE_B registrou `RxDone: DATA VALID`, peer 1, message ID `(1,1)`, destino
   2, conteúdo correto, 26 bytes e CRC válido.
5. NODE_B preparou um ACK de 13 bytes para `(1,1)`, registrou staging/readback
   de 13 bytes e `PHYSICAL TxDone: ACK`.
6. NODE_A registrou `RxDone: ACK VALID`, peer 2, para `(1,1)`, 13 bytes e CRC
   válido, encerrando a sessão.

Ambos terminaram em estado `COMPLETE` (`state=6`), com uma tentativa de TX,
uma recepção aceita, zero duplicatas e zero contadores de rejeição. Ambos os
logs informam retorno do driver a LoRa standby. Não houve retry nem sessão
automática posterior.

### Métricas reportadas pelos receptores

| Receptor | Quadro | RSSI do driver | SNR do driver |
|---|---|---:|---:|
| NODE_B | DATA A→B | `RSSI_q4=-168` (−42 dBm equivalente) | `SNR_q4=40` (+10,0 dB equivalente) |
| NODE_A | ACK B→A | `RSSI_q4=-160` (−40 dBm equivalente) | `SNR_q4=38` (+9,5 dB equivalente) |

Os valores vieram dos registradores/driver do SX1278, com unidades q4
convertidas pela implementação existente. Não foram medidos por instrumento
externo e não caracterizam potência, alcance ou qualidade estatística do
enlace.

## Evidências e conclusão

- [Log serial completo do NODE_A](bench-runs/2026-11-17/2b2m/physical-node-a-serial.log)
- [Log serial completo do NODE_B](bench-runs/2026-11-17/2b2m/physical-node-b-serial.log)
- [Hashes finais das imagens](bench-runs/2026-11-17/2b2m/firmware-sha256.txt)
- [Validação de software e sanitizers](BENCH_RA02_STAGE2B2M_SOFTWARE_VALIDATION.md)

**Conclusão: PASS para a primeira transferência experimental DATA/ACK física.**
O teste demonstra entrega de uma mensagem DATA e validação de ACK
correspondente na configuração curta de bancada. Não demonstra persistência,
autenticação, DTN, confiabilidade estatística, alcance nem EIRP. Os MACs foram
redigidos dos logs versionados.
