# Etapa 2B.2H — dossiê de qualificação para primeiro PING físico

**Preparado em:** 17/11/2026. **Branch:** `feature/ra02-esp32-bench`.
**Estado:** **BLOCKED — NO RF TX**. Este formulário não é um laudo, licença,
autorização de transmissão nem evidência de ensaio realizado.

## 1. Evidência já existente versus pendências

| Bloco | Comprovado | Ainda não validado |
|---|---|---|
| NODE_A/WROOM ID 1 | SPI, RX 10 s, standby e readback FIFO TX (2B.2D); novo build/ELF CI PASS | FIFO RX física com pacote real; boot da versão atual |
| NODE_B/DevKit ID 2 | SPI, RX 10 s, standby e readback FIFO TX (2B.2D); novo build/ELF CI PASS | FIFO RX física com pacote real; boot da versão atual |
| 2B.2E | Verificador RF fail-closed, host/build offline | Evidências e enquadramento RF reais |
| 2B.2F | Ingresso RX→transporte, testes host e builds CI | Boot ESP32 e recepção real |
| 2B.2G | Simulação host da sequência SX1278, 13 testes host | Driver TX físico, PA, TxDone real |
| Enlace | A↔B simulado com falhas determinísticas | A↔B RF em ambos os sentidos |

O firmware embarcado continua sem driver TX e com a FSM `LOCKED`. Não converter
SIMULATED em resultado de bancada. A 2B.2H não fecha o gate RF da Etapa 2B.2.

## 2. Identificação física — preencher somente com evidência real

| Campo exigido | NODE_A/ID 1 | NODE_B/ID 2 |
|---|---|---|
| Foto/identificação da placa, pinagem, jumper e versão | PENDENTE | PENDENTE |
| RA-02: fabricante, marcações, revisão e foto | PENDENTE | PENDENTE |
| Caminho de saída PA até o conector (RFO ou PA_BOOST) | PENDENTE | PENDENTE |
| Antena fornecida: modelo, frequência, tipo de conector | PENDENTE | PENDENTE |
| Ganho máximo, tolerância e origem da especificação | PENDENTE | PENDENTE |
| Perda mínima de cabos/conectores/adapter e incerteza | PENDENTE | PENDENTE |
| Fonte 3,3 V, cabos, terra, corrente sob carga TX | PENDENTE | PENDENTE |
| VCC mínimo/transientes/brownout observados | PENDENTE | PENDENTE |
| ELF/firmware hash, configurações, versão ESP-IDF | PENDENTE | PENDENTE |
| Porta física por `/dev/serial/by-path/` no dia do ensaio | PENDENTE | PENDENTE |

Histórico: NODE_A esteve em `usb-0:4` e NODE_B em `usb-0:1` (respectivamente
`/dev/ttyUSB1` e `/dev/ttyUSB0`). Esses nomes **não são identificação atual**:
reconfirmar portas, placa, revisão do jumper NODE_A e GPIOs antes de gravar.

## 3. Medição, conformidade e instrumentação — pendências

| Registro obrigatório | Evidência a arquivar | Situação |
|---|---|---|
| Local, data/hora, responsável e autorização institucional | Aprovação documentada | PENDENTE |
| Tipo do ensaio: conduzido, confinado ou irradiado | Método, diagrama e justificativa | PENDENTE |
| Enquadramento legal/homologação/certificação aplicáveis | Revisão humana técnica | PENDENTE |
| Parâmetros RF e duração/contagem autorizados | Perfil assinado para o ensaio | PENDENTE |
| Seleção física de PA e configuração de potência | Esquema/fabricante e revisão independente | PENDENTE |
| Potência conduzida máxima + incerteza | Medição com instrumento calibrado | PENDENTE |
| Ganho máximo e perda mínima da cadeia RF | Documento ou medição/calibração | PENDENTE |
| EIRP superior e comparação ao regime aplicável | Memória de cálculo e revisão técnica | PENDENTE |
| Emissões fora da faixa, harmônicas e espúrias | Relatório de laboratório | PENDENTE |
| Integridade de VCC sob pico de corrente TX | Oscilograma e limites documentados | PENDENTE |
| Proteção do receptor/carga/atenuação/isolação | Diagrama e cálculo da potência admissível | PENDENTE |
| Instrumentos, cargas, atenuadores e calibração | Modelos, faixa, identificação e validade | PENDENTE |
| Plano de desligamento em falha SPI, timeout ou brownout | Procedimento e responsável presente | PENDENTE |

O cálculo informativo usado na triagem é:

`EIRP_upper = P_conduzida_máx + G_antena_máx - L_caminho_mín + U`

Os números devem ter unidades, incertezas e origem verificáveis. A avaliação
dos limites legais depende do regime aplicável e da revisão competente. Mesmo
`READY_FOR_HUMAN_REVIEW` **não autoriza TX**. Consultar o
[gate RF](BENCH_RA02_STAGE2B2_RF_GATE.md), com suas fontes e requisitos.

**Não interligar diretamente duas saídas RF.** Ensaio conduzido requer carga,
atenuação e proteção dimensionadas, com aprovação do laboratório. Antenas não
identificadas ficam excluídas.

## 4. Sequência de gates (nenhum libera TX sozinho)

| Gate | Condição de aprovação | Estado |
|---|---|---|
| G0 — software | Host/sanitizadores; ESP-IDF 5.5.6, builds independentes, auditoria ELF | **PASS em CI**; sem boot em placa |
| G1 — montagem | Fotos, antenas, conectores, caminho PA, fonte | BLOQUEADO |
| G2 — conformidade | Enquadramento, local e autorização | BLOQUEADO |
| G3 — RF/instrumentos | Calibração, potência, emissões, EIRP, proteção | BLOQUEADO |
| G4 — TX físico | Driver revisado, sem autoarmar; testes e recuperação segura | BLOQUEADO |
| G5 — sessão | Responsável presente, direção, tempo e quantidade autorizados | BLOQUEADO |
| G6 — enlace | PING A→B e depois B→A com logs físicos | NÃO EXECUTADO |

G1–G5 são cumulativos e precisam de aprovação humana verificável. Scripts,
flags e testes host não podem alterar o estado dos gates.

**Atualização G0 (17/11/2026):** a [execução ESP-IDF dual-node](https://github.com/leofernandesc/LoRa-TvBox/actions/runs/44173270343)
passou nos dois perfis (`1042/1042`, binário `0x324e0` em cada, esp32/4MB,
auditoria ELF sem símbolos host). O [CI host do mesmo commit](https://github.com/leofernandesc/LoRa-TvBox/actions/runs/44173270209)
passou normal e sanitizado. Ver [relatório CI](BENCH_RA02_STAGE2B2_FGH_CI_RUN_2026-11-17.md).
Isto encerra as verificações **de software** de G0; G1–G5 continuam BLOQUEADOS.

## 5. Ensaio futuro — somente se G0–G5 forem encerrados

1. Desenergizar, fotografar/identificar ambos os nós, rádios, antenas, GPIOs,
   fonte e conectores; inspecionar o jumper anteriormente reparado no NODE_A.
2. Arquivar revisão regulatória, método, proteção RF, medições e instrumentos.
3. Implementar e revisar em entrega separada o futuro **driver TX físico**.
   A sombra host 2B.2G não é um driver real nem pode ser destravada por flag.
4. Reexecutar testes, builds e auditorias de ambos os perfis; registrar SHA,
   hashes, imagem gravada e caminho físico da porta de cada placa.
5. Com responsável presente e autorização expressa, configurar B como RX,
   executar **um único PING A→B** e registrar bytes, peer/seq, IRQ/CRC,
   `TxDone`/`RxDone` reais, RSSI/SNR e standby confirmado.
6. Rever resultados antes de ensaiar **um único PING B→A** sob as mesmas
   condições, depois retornar ambos os rádios a standby.
7. Arquivar relatórios e logs **inclusive falhas**; não preencher lacunas com
   valores sintéticos e não declarar alcance de campo.

Abortar por: brownout, antena/caminho PA indefinido, instrumento saturado,
emissões indevidas, SPI inconclusivo, timeout, TxDone inesperado, erro de
retorno a standby, porta/nó ambíguo ou ausência do responsável. Sem retry.
Se standby não puder ser confirmado, interromper a alimentação segundo o
procedimento físico de segurança aprovado.

## 6. Registro do futuro experimento — ainda NÃO EXECUTADO

- ID de sessão, local, responsável, autorização, modalidade e duração: PENDENTE.
- Identificação de montagem, antenas, medições e parecer técnico: PENDENTE.
- ELF/firmware e hashes NODE_A/NODE_B, perfis e portas: PENDENTE.
- PING A→B: `TxDone` físico, `RxDone`, FIFO RX, CRC, peer/seq, RSSI/SNR,
  tempos e standby: **NÃO EXECUTADO**.
- PING B→A: mesmos campos: **NÃO EXECUTADO**.
- Falhas, ação corretiva, conclusão e aprovação: PENDENTE.

Ver também [procedimento do primeiro PING](FIRST_RF_PING_PROCEDURE.md),
[2B.2F](BENCH_RA02_STAGE2B2F_RX_BRIDGE.md),
[2B.2G](BENCH_RA02_STAGE2B2G_TX_SHADOW.md) e
[preflight 2B.2E](BENCH_RA02_STAGE2B2E_RF_PREFLIGHT.md).
