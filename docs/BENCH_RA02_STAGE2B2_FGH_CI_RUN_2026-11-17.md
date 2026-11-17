# Consolidação CI das etapas 2B.2F/2B.2G/2B.2H — 17/11/2026

**Commit executado:** `6edc76cbbfebad1d0d37a51f16cbcf2f155cd3b7`.
**Branch:** `feature/ra02-esp32-bench`. **Modalidade:** CI sem hardware.

| Verificação | NODE_A/ID 1 | NODE_B/ID 2 |
|---|---|---|
| ESP-IDF | v5.5.6 | v5.5.6 |
| Target / flash | esp32 / 4 MB | esp32 / 4 MB |
| Configuração/diretório | sdkconfig.bench-node-a.defaults / build/ci-node-a | sdkconfig.bench-node-b.defaults / build/ci-node-b |
| Build Ninja | **PASS 1042/1042** | **PASS 1042/1042** |
| Imagem do aplicativo | `0x324e0` bytes | `0x324e0` bytes |
| Auditoria `tools/audit_firmware.py` | **PASS** | **PASS** |
| Macro host e símbolos `ltv_sim_`, `ra02_tx_shadow_` | ausentes | ausentes |
| Flash / monitor / RxDone | **NÃO EXECUTADOS** | **NÃO EXECUTADOS** |

- [ESP-IDF dual-node build (RF locked) — PASS](https://github.com/leofernandesc/LoRa-TvBox/actions/runs/44173270343), dois jobs independentes com imagem oficial Espressif `v5.5.6`.
- [Host link validation — PASS](https://github.com/leofernandesc/LoRa-TvBox/actions/runs/44173270209): suíte de **13 grupos** e ASan/UBSan, ambos executados no GitHub Actions.
- Ao publicar 2B.2F/2B.2G houve falha CI de permissão (`Permission denied`) porque os scripts em `tools/` perderam o modo executável durante o upload. O commit `1cdbe75185f5a109827e892ef14994d76d84dddd` restaurou `100755` em ambos os arquivos sem mudar conteúdo. O CI passou em seguida; não foi falha de teste/compilação.
- O executor de desenvolvimento não possuía `idf.py`. A evidência real das compilações dos dois nós é o CI citado, sem alegação de build IDF local.

**Segurança e limites:** o workflow apenas compila e audita; não acessa serial,
RA-02, GPIO, PA ou transmissão. O backend TX permanece bloqueado em produção,
e o gate RF exige revisão física, instrumentação, enquadramento e autorização.
FIFO RX real, `RxDone` físico, alimentação sob TX e enlace irradiado
**continuam não validados**.
