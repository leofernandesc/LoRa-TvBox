# LoRa-TvBox — rede oportunista LoRa/DTN para embarcações

> **Estado:** proposta arquitetural v0.1, sujeita à revisão com a equipe e o orientador. **Não há firmware implementado neste repositório.**

## Objetivo

Estudar e desenvolver a comunicação LoRa entre embarcações fluviais que coletam registros de GPS e parâmetros ambientais (CO, CO₂ e temperatura), mantêm seus registros durante períodos sem infraestrutura e trocam informações quando se encontram. Ao encontrar um gateway, a embarcação deve transferir os registros ainda não confirmados nesse gateway.

Nesta fase o escopo é **exclusivamente o subsistema LoRa/DTN no ESP32, com ESP-IDF**. Sensores físicos, armazenamento definitivo na TV-Box e integração ESP32–TV-Box ficam fora de escopo. Dados simulados e uma interface abstrata de armazenamento poderão ser usados em etapas futuras, sem fixar agora a tecnologia de persistência.

## Visão proposta

- **Embarcação:** coleta (futuramente), transporta, descobre pares, recebe, mantém e replica registros, participando de sincronização bilateral.
- **Gateway:** ponto de coleta com persistência e confirmação de recebimento; transferência prioritariamente barco → gateway.
- **Rede:** encontros oportunistas, comunicação LoRa ponto a ponto (*raw LoRa*, não LoRaWAN), com sessão e confirmações; não pressupõe conectividade permanente, malha estável nem rota até o gateway.
- **Regra de segurança de dados:** o ACK de outro barco **não autoriza apagar** o registro local. Políticas de descarte, inclusive depois de confirmação do gateway, ainda exigem decisão.
- **Prioridade:** registros mais recentes primeiro, com mecanismo de progresso para os antigos; sessões interrompidas retomam em encontros posteriores.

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
