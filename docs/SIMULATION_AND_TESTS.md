# Guia de Simulações de Rede e Validação Automatizada

Implementação de referência:
- Simulador de Rede: [`sim/lora_phy.py`](../sim/lora_phy.py), [`sim/dtn_sim.py`](../sim/dtn_sim.py) e [`sim/run_simulations.py`](../sim/run_simulations.py)
- Testes em Host C: [`tests/host/CMakeLists.txt`](../tests/host/CMakeLists.txt) e [`tests/host/test_all.c`](../tests/host/test_all.c)
- Testes em Python: [`tests/test_python_suite.py`](../tests/test_python_suite.py)

---

## 1. Modelo Físico e de Mobilidade do Simulador (`sim/`)

O simulador modela janelas de contato móveis aquaviárias combinando:
1. **Equação Exata Semtech de *Time-on-Air* (`lora_time_on_air_s`):** calcula duração de símbolo $T_{\text{sym}} = \frac{2^{SF}}{BW}$, otimização `LDRO` automática quando $T_{\text{sym}} \ge 16\,\text{ms}$, cabeçalho explícito, CRC e Coding Rate.
2. **Propagação sobre Rios (`river_link_metrics`):** perda de percurso log-distância com expoente $n = 2{,}95$ (refletindo zona de Fresnel rasante sobre lâmina d'água com antenas a ~1,8 m do casco) + sombreamento log-normal ($\sigma = 3{,}5\,\text{dB}$) + limiar logístico de recepção baseado na sensibilidade real de cada chip (`SX1262` com ganho RX reforçado vs `SX127x`).
3. **Geometria de Cruzamento e Contenção:**
   - **Cruzamento Frontal (*Head-On Pass*):** duas embarcações cruzando em sentidos opostos ($v_{\text{rel}} = 50\,\text{km/h} \approx 13{,}9\,\text{m/s}$, separação lateral de `120 m` na calha do rio) com acervo realista de `15.000 amostras` na TV Box (`30%` já previamente conhecidas em comum).
   - **Congestionamento de Porto:** `8 embarcações` simultâneas tentando descarregar rajadas em `1 Gateway terrestre` durante `30 s`, comparando canal único sem escuta vs **CAD + 8 canais ortogonais de 500 kHz em 915–928 MHz**.

---

## 2. Resultados de Referência das Simulações

Executando `python -m sim.run_simulations`:

### 2.1 Tempo no Ar de Pacote Cheio (255 Bytes)
| Perfil de Rádio | Frequência | Banda / SF | Sensibilidade | ToA (255 Bytes) |
|---|---:|---|---:|---:|
| **Heltec LoRa V4 (`SX1262`)** | `916,70 MHz` | `BW 500 kHz / SF7` | `-118,5 dBm` | **`99,90 ms`** |
| **Bancada RA-02 (`SX1278` Wide)** | `433,92 MHz` | `BW 500 kHz / SF7` | `-117,0 dBm` | **`99,90 ms`** |
| **Bancada RA-02 (`SX1278` Narrow)** | `433,92 MHz` | `BW 125 kHz / SF7` | `-123,0 dBm` | **`399,62 ms`** |

### 2.2 Cruzamento Frontal no Rio ($v_{\text{rel}} = 50\,\text{km/h}$, 15.000 amostras, 30% já em comum)
| Estratégia / Protocolo | Amostras Inéditas Transferidas | Volume Útil Equivalente | Duplicatas Desperdiçadas | Pacotes RF | Tempo Ativo |
|---|---:|---:|---:|---:|---:|
| **`legacy_pdf`** *(Stop-and-Wait JSON + Flask HTTP)* | `487` | `8,56 KB` | `150` | `1.288` | `215,4 s` |
| **`naive_push_v1`** *(1 reg/pkt sem inventário/SACK)* | `5.429` | `95,43 KB` | `4.477` | `9.951` | `118,3 s` |
| **`burst_dtn_fixed`** *(Rajada 255B + SACK + Bloom + Delta)* | **`10.500` (100%)** | **`184,57 KB`** | **`0`** | **`360`** | **`35,5 s`** |
| **`burst_dtn_adr`** *(Rajada 255B + SACK + Bloom + ADR)* | **`10.500` (100%)** | **`184,57 KB`** | **`0`** | **`360`** | **`35,5 s`** |

> **Conclusão experimental:** A combinação de **BW 500 kHz / SF7**, **pacotes de 255 B em rajada de 32 slots**, **Selective ACK por bitmap**, **Filtro de Bloom no Handshake** e **compressão delta de 7 B/amostra** transfere **> 21x mais dados úteis** que o protótipo legado usando **3,5x menos pacotes RF** e eliminando transmissões duplicadas.

### 2.3 Contenção Multi-Nó em Porto (8 Barcos + 1 Gateway em 30 s)
- **Canal Único sem CAD/Escalonamento:** `0 rajadas concluídas` (`41 colisões` severas).
- **CAD + 8 Canais de 500 kHz + Escalonamento:** **`41 rajadas concluídas` (`40.672 amostras` descarregadas em 30 s)**.

---

## 3. Como Executar os Testes Automatizados

### 3.1 Suíte C em Host (`tests/host/test_all.c`)
Compila o código C real de todos os componentes (`lora_hal`, `telemetry_codec`, `dtn_protocol` e `tvbox_bridge`) sem depender de hardware físico conectado:

```bash
# Linux / macOS / MinGW
cmake -S tests/host -B build_host
cmake --build build_host
./build_host/test_lora_dtn_host
```

No **Windows PowerShell com Visual Studio (MSVC + Ninja)**:
```powershell
cmd /c '"C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\VsDevCmd.bat" -arch=x64 -no_logo && cmake -S tests/host -B build_host -G Ninja && cmake --build build_host && build_host\test_lora_dtn_host.exe'
```

**O que a suíte C valida automaticamente:**
1. Presets de pinagem/banda para **Heltec V4, V3, V2 e RA-02 433 MHz** e cálculo exato de `ToA = 99.904 µs` para `255 B`.
2. Sequências SPI dos drivers `SX1262` (limpeza do bit 2 em `0x0889` para 500 kHz, ganho `0x96`, FEM) e `SX1278` (*Errata 2.1* `0x36=0x02` / `0x3A=0x7F`, `RegIrqFlags` *write-1-to-clear*, CAD e TX de 255 B).
3. Precisão submétrica/métrica do codec de GPS + sensores em `18 B` e empacotamento sem deriva de `32 amostras` em `237 B`.
4. Fluxo completo multi-salto (`Barco 1 <-> Barco 2 -> Gateway Terrestre`) tanto em **915 MHz** quanto em **433 MHz**, com perda aleatória de `10%` no canal RF, economia por Filtro de Bloom, remontagem de mensagem fragmentada de `900 bytes` e expurgo exclusivo após `GATEWAY_CUSTODY` autenticado.
5. Codificação/decodificação `COBS + CRC16-CCITT` e rejeição de corrupção de bits.

### 3.2 Suíte Python e Simulações Rápidas
```bash
# Testes unitários e de integração SQLite + COBS + Codec + Simulador
python -m unittest discover -s tests -p "test_*.py" -v

# Executar todos os cenários comparativos básicos
python -m sim.run_simulations
```

### 3.3 Co-Simulação por Eventos Discretos (`SimPy` + `NetworkX` + `SciPy` + Código C Nativo via `ctypes`)
O script [`sim/simpy_cosim_experiments.py`](../sim/simpy_cosim_experiments.py) carrega a biblioteca compartilhada compilada diretamente do código C do firmware (`build_host/lora_dtn_cosim.dll` via [`sim/native_c_bridge.c`](../sim/native_c_bridge.c)) e executa três experimentos completos:
1. **Varredura de Janela de Contato (`2 s` a `60 s`):** avalia o impacto do intervalo de beacon (`1,5 s` vs `8,0 s`), perda de pacotes (`15%` com recuperação via `Selective ACK`) e banda (`915 MHz BW500` vs `433 MHz BW125`).
2. **Monte Carlo de Embarcações Amazônicas (`12 km/h` a `85 km/h`):** trajetórias com sombreamento estocástico correlacionado (`SciPy`).
3. **Rede Fluvial Multi-Salto de 6 Horas (`SimPy` + `NetworkX`):** 7 embarcações e 2 Gateways terrestres transportando amostras de comunidades isoladas por até 4 saltos.

```powershell
# Instalar dependências científicas no ambiente virtual
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements-sim.txt

# Executar a co-simulação e gerar gráficos PNG + JSON em docs/assets/
.\.venv\Scripts\python.exe -m sim.simpy_cosim_experiments
```

Gráficos gerados automaticamente em `docs/assets/`:

![Varredura de Janela de Contato RF](assets/sim_contact_window_sweep.png)

![Desempenho por Perfil de Embarcação Amazônica](assets/sim_boat_speeds_amazon.png)

Dados brutos em JSON: [`docs/assets/cosim_results.json`](assets/cosim_results.json)
