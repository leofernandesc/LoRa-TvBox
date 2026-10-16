# ESP-IDF e ferramentas auxiliares — alinhamento com proposta v1.0

**Situação:** nenhuma ferramenta está instalada/configurada por esta documentação. Hardware de referência informado: **Heltec LoRa V4**, que presumimos ser a **WiFi LoRa 32 V4 (ESP32-S3 + SX1262)**; confirmar V4 R2/R8, revisão V4.2/V4.3 e variante de frequência/potência antes de codificar pinagem e RF. Versão exata do ESP-IDF ainda em aberto. Consultar antes a [Proposta Arquitetural v1.0](PROPOSTA_ARQUITETURAL_V1.md).

## 1. Framework

Implementar firmware com **ESP-IDF nativo**. Aproveitar FreeRTOS, SPI, sistema de eventos, timers, logging, configuração e testes suportados pela versão escolhida. Não portar diretamente a biblioteca LoRa.h do Arduino.

A camada Radio HAL deve isolar o transceptor **SX1262** da Heltec WiFi LoRa 32 V4, após confirmar a versão real da placa. Avaliar driver ESP-IDF compatível com licença, manutenção, controle do front-end RF/PA da revisão de PCB, interrupções e operações não bloqueantes. Ter presença no Espressif Component Registry **não** é sinônimo de componente mantido pela própria Espressif.

## 1.1 Hardware oficial — referência

- [Heltec WiFi LoRa 32 V4 — documentação do fabricante](https://wiki.heltec.org/docs/devices/open-source-hardware/esp32-series/lora-32/wifi-lora-32-v4/): ESP32-S3R2, SX1262, 16 MB flash, 2 MB PSRAM na variante R2; variante R8 oferece 8 MB PSRAM.
- [Heltec V4 — produto e diferenças de versão](https://heltec.org/project/wifi-lora-32-v4/): há variantes e revisões com diferenças de GPIO, front-end RF e potência máxima de **hardware**, que não representa automaticamente potência **legal** de operação.
- [LoRa Alliance — LoRaWAN L2 1.0.4](https://lora-alliance.org/wp-content/uploads/2021/11/LoRaWAN-Link-Layer-Specification-v1.0.4.pdf): topologia estrela de estrelas com gateway e Network Server; inadequada como substituto direto do intercâmbio oportunista barco↔barco.
- [Anatel — radiação restrita](https://www.gov.br/anatel/pt-br/regulado/radiofrequencia/radiacao-restrita): definir potência, canal, certificação e antena somente após verificar conformidade da configuração exata.

## 2. MCP oficial de documentação — indicado já na fase de planejamento

A Espressif oferece MCP remoto com documentação e referências técnicas atualizadas. Ele pesquisa datasheets, TRMs, SDK e guias de projeto. No Codex CLI, a instrução oficial é:

    codex mcp add espressif-docs --url "https://mcp.espressif.com/docs"

Depois consultar a lista pelo comando:

    codex mcp list

O serviço requer internet e autenticação via GitHub/WeChat. Uso recomendado: pedir ao Codex para consultar o MCP antes de afirmar uma API, periférico, requisito de memória, driver ou pinagem. Não substitui testes de hardware.

Fonte: https://developer.espressif.com/blog/2026/04/doc-mcp-server/

## 3. MCP local do ESP-IDF — indicado quando houver projeto e placa

As versões atuais do ESP-IDF documentam um servidor MCP de projeto, com ações como set target, build, flash, clean, create project e monitor serial. Com ESP-IDF instalado e ambiente ativado:

    idf.py mcp-server

Se a instalação usar o ESP-IDF Installation Manager (EIM) compatível:

    eim run "idf.py mcp-server"

O recurso MCP deve ter sido incluído na instalação. Integração no agente depende do ambiente. **Build/flash/monitor exigem acesso ao toolchain e, para flash/monitor, ao dispositivo físico; Codex em nuvem não recebe automaticamente acesso ao USB de seu PC.** Usar o MCP remoto de docs na nuvem; usar MCP local no desenvolvimento no computador quando aplicável.

Fonte: https://docs.espressif.com/projects/esp-idf/en/latest/esp32c6/api-guides/tools/idf-py.html

## 4. Skills

Repositório oficial: https://github.com/espressif/skills — coleção de agent skills da Espressif. Na inspeção desta proposta (outubro/2026), seu diretório skills/ continha apenas o marcador .gitkeep: **não identificamos uma skill oficial específica de ESP-IDF disponível para recomendar instalação neste momento**. Reavaliar posteriormente, evitando instalar coleção vazia por automatismo.

Uma skill específica deste projeto poderá ser criada no futuro com regras para: consultar a documentação oficial, seguir as decisões arquiteturais aprovadas, não inventar GPIOs/chip, usar ESP-IDF, limitar escopo de mudanças, validar build/testes e registrar evidências. Por enquanto, basta a documentação versionada no repositório.

## 5. Estrutura de pastas sugerida (futura, não criada)

- README.md
- docs/ (arquitetura, protocolo, decisões, testes e fontes)
- main/ (entrada de aplicação ESP-IDF)
- components/radio_hal/ (SX1262, front-end RF dependente da revisão V4)
- components/discovery/
- components/session/
- components/exchange/ (snapshot e envio direto; **sem inventário prévio obrigatório** no baseline)
- components/transfer/
- components/record_store/ (interface abstrata TV Box ou microSD; backend físico **não escolhido**)
- components/gateway/ (ACK de persistência e descarregamento; backend internet fora do escopo)
- components/telemetry/
- test/ (testes de unidades e de protocolo; organização conforme suporte da versão IDF)
- tools/ (simulações e análise de logs em ambiente hospedeiro)
- CMakeLists.txt e sdkconfig.defaults (quando iniciar firmware)
- AGENTS.md (opcional: fluxo de trabalho com Codex quando as decisões estiverem aprovadas)

**Não gerar automaticamente as pastas vazias ou os arquivos de firmware na fase arquitetural.** Componentes podem ser consolidados após ensaios do MVP; evitar granularidade artificial.

## 6. Regras propostas de uso do Codex

- Primeiro consultar README, PROPOSTA_ARQUITETURAL_V1, ARCHITECTURE, PROTOCOL, DECISIONS e VALIDATION.
- Não presumir modelo, pinagem, biblioteca, banda nem configuração RF.
- Para APIs ESP-IDF usar documentação oficial/MCP e registrar versão e alvo.
- Respeitar a distinção: entre barcos, **best-effort, envio direto e deduplicação assíncrona**; no gateway, **ACK autenticado após persistência durável** e exclusão de IDs confirmados.
- Beacons **10 s ±2 s (barcos)** e **5 s ±1 s (gateways)** são hipóteses de teste, não valores certificados; não aplicar sem caracterizar tempo no ar, colisões e restrições RF.
- Não incluir código concreto de TV Box, cartão SD, servidor central ou aquisição de sensores na fase atual sem nova aprovação.
- A cada entrega pequena: revisão arquitetural, compilação com target conhecido, teste determinístico, logs/evidências.
- Nunca flash, deploy ou mudança de hardware sem instrução específica.
- Evitar simular “aprovado no campo” com um teste de bancada.
