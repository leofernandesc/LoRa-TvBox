# LoRa-TvBox — rede oportunista LoRa/DTN para embarcações

> **Estado:** proposta arquitetural v0.1, sujeita à revisão com a equipe e o orientador. **Não há firmware implementado neste repositório.**

## Objetivo

Estudar e desenvolver a comunicação LoRa entre embarcações fluviais que coletam registros de GPS e parâmetros ambientais (CO, CO₂ e temperatura), mantêm seus registros durante períodos sem infraestrutura e trocam informações quando se encontram. Nesta fase, o hardware de referência informado é **Heltec WiFi LoRa 32 V4 (ESP32-S3 + SX1262)**, com subvariante/revisão da placa ainda a confirmar. Ao encontrar um **gateway fixo em terra firme** (por exemplo, em um porto ou vila), a embarcação transfere tanto os registros originados nela quanto os registros de outras embarcações que armazenou durante o percurso, evitando retransmitir o que o gateway já possui.

Nesta fase o escopo é **exclusivamente o subsistema LoRa/DTN no ESP32, com ESP-IDF**. Sensores físicos, armazenamento definitivo na TV-Box e integração ESP32–TV-Box ficam fora de escopo. Dados simulados e uma interface abstrata de armazenamento poderão ser usados em etapas futuras, sem fixar agora a tecnologia de persistência.

## Visão proposta

- **Embarcação:** coleta (futuramente), transporta, descobre pares, recebe, mantém e replica registros, participando de sincronização bilateral.
- **Gateway:** infraestrutura **fixa em terra firme** (porto, vila ou outro ponto estratégico) **conectada à internet**, que recebe **todo o acervo disponível** a bordo, de origens próprias e de terceiros; o objetivo da sessão é descarregar todos os registros que ainda faltem ao gateway, com ACK após persistência. A transferência LoRa é barco → gateway.
- **Rede:** encontros oportunistas, comunicação LoRa ponto a ponto (*raw LoRa*, não LoRaWAN), com sessão e confirmações; não pressupõe conectividade permanente, malha estável nem rota até o gateway.
- **Regra de retenção preferida:** ACK de **outro barco** não autoriza exclusão; depois de um **ACK autenticado de gateway referente a registro duravelmente armazenado**, o barco pode remover **somente esse registro confirmado**. Sem ACK válido, preserva o dado. A eventual confirmação de armazenamento na nuvem é distinta do recibo local do gateway; detalhes de segurança/journal seguem em definição.
- **Prioridade:** registros mais recentes primeiro, independentemente da embarcação de origem; contatos de duração imprevisível permitem sincronização parcial. Qualquer estratégia futura para evitar retenção indefinida dos antigos deve respeitar essa prioridade principal.


## Requisitos de encontro já confirmados

- O contato entre barcos **não possui duração previsível**: as trajetórias podem ser opostas, paralelas ou transversais. O protocolo deve obter progresso útil desde os primeiros pacotes, sem exigir janela mínima de contato ou uma etapa longa de inventário antes de começar a transferir registros recentes.
- Todo registro conserva permanentemente sua **origem** (ID do barco criador), mesmo quando transmitido por outro barco. O endereço do transmissor de um frame é distinto dessa origem.
- O gateway recebe **todo o acervo disponível no barco**, incluindo dados replicados de terceiros. **Descarregar = transferir integralmente ao gateway**; a política preferida é **excluir progressivamente apenas os registros que o gateway confirmou ter armazenado duravelmente**, sem apagar pendentes em contatos interrompidos. A confirmação de uma sessão não deve servir como autorização genérica para apagar registros não confirmados.
- O protocolo de rádio escolhido como baseline é **LoRa ponto a ponto (raw LoRa) + DTN própria**, não LoRaWAN, porque as embarcações precisam se comunicar diretamente fora do alcance de qualquer gateway.
- **Conectividade confirmada:** gateways têm internet e podem compartilhar dados sem depender da distância entre instalações. **Arquitetura recomendada, ainda não aprovada:** cada gateway grava com segurança no local e sincroniza de forma assíncrona com um serviço/base central comum (topologia hub-and-spoke, em vez de comunicação direta ponto a ponto entre gateways). O backend da internet continua fora do escopo de implementação LoRa atual.

## Documentação

1. [Arquitetura e comportamento](docs/ARCHITECTURE.md)
2. [Proposta de protocolo LoRa/DTN](docs/PROTOCOL.md)
3. [Decisões tomadas e questões em aberto](docs/DECISIONS.md)
4. [Estratégia de validação](docs/VALIDATION.md)
5. [Ambiente ESP-IDF, MCP e ferramentas](docs/TOOLING.md)
6. [Análise da implementação anterior](docs/LEGACY_REVIEW.md)

## Fontes

- [Protótipo anterior](https://github.com/danilo-uea/tv-box_baniwa): referência histórica, não base para portar o protocolo.
- [Moreira et al., *Otimização da Taxa de Dados LoRa através de Caracterização Prévia para Transmissão em Cenários de Floresta com Eficiência Energética*, SBCUP 2026](https://sol.sbc.org.br/index.php/sbcup/article/view/43309): estudo sobre desempenho do enlace e seleção de SF/BW/potência; **não apresenta um protocolo DTN de troca entre embarcações**.
- [ESP-IDF — documentação oficial](https://docs.espressif.com/projects/esp-idf/).

## Orientação de desenvolvimento

Nenhuma implementação de firmware deve começar antes de esclarecer as questões críticas em [DECISIONS.md](docs/DECISIONS.md). Todos os tempos, frequências, tamanhos de mensagem e parâmetros RF eventualmente citados na documentação são hipóteses de projeto, não configurações aprovadas.
