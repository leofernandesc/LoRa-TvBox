# LoRa-TvBox — Proposta de Arquitetura

**Versão 1.0 — síntese para discussão com o orientador**  
**Status:** arquitetura preliminar, sujeita à validação. O escopo atual de desenvolvimento é o subsistema de comunicação LoRa/DTN com ESP-IDF.

## 1. Arquitetura geral

O sistema utilizará uma rede **DTN sobre LoRa ponto a ponto (P2P)**, composta por três elementos:

- **Embarcações:** nós móveis que coletam, armazenam e trocam registros ambientais próprios e recebidos de outros barcos.
- **Gateways terrestres:** nós fixos que recebem e armazenam os registros transportados pelas embarcações.
- **Servidor central:** consolida, pela internet, os registros encaminhados pelos diferentes gateways.

```mermaid
flowchart TB
    A["Embarcação A"] <-->|"LoRa P2P"| B["Embarcação B"]
    B <-->|"LoRa P2P"| C["Embarcação C"]
    B -->|"Descarregamento LoRa"| G1["Gateway terrestre 1"]
    C -->|"Descarregamento LoRa"| G2["Gateway terrestre 2"]
    G1 -->|"Internet"| S[("Servidor central")]
    G2 -->|"Internet"| S
```

As embarcações operam de forma oportunista, independentemente de conexão permanente com gateways ou com a internet. O hardware de referência é a **Heltec LoRa V4**, com variante e revisão exatas a confirmar.

## 2. Descoberta e estabelecimento de sessão

Os dispositivos anunciam sua presença por beacons periódicos. Valores iniciais para experimentação:

| Dispositivo | Intervalo nominal | Variação aleatória |
|---|---:|---:|
| Embarcação | **10 s** | ±2 s |
| Gateway | **5 s** | ±1 s |

Ao detectar outro dispositivo, o nó tenta iniciar a sessão imediatamente, realizando autenticação e negociação. O rádio opera em **half-duplex**, com **uma sessão ativa por transceptor**.

A comunicação com gateways terá prioridade sobre a troca entre embarcações. Durante sessões barco–barco, serão previstas janelas periódicas de escuta para detectar gateways; a troca de sessão ocorrerá entre transmissões, sem interromper um pacote.

## 3. Troca de registros entre embarcações

A comunicação será **bidirecional**, com pequenos lotes alternados entre os participantes, seguindo estas regras:

1. Cada sessão utiliza um conjunto de registros (*snapshot*) definido no início do encontro, organizado do **mais recente para o mais antigo**, independentemente do barco de origem.
2. Cada pacote LoRa transporta **um registro ambiental**. A transmissão começa diretamente, sem inventário prévio obrigatório.
3. O receptor encaminha os registros a um buffer de entrada e ao datalogger, com **deduplicação assíncrona**.
4. A troca entre barcos é **best-effort**: perdas ou interrupções não exigem retransmissão imediata, e os dados originais são preservados.
5. Um reencontro recomeça pelos registros mais recentes; após sessões concluídas, um *cooldown* por vizinho evita trocas repetitivas.

O tamanho dos lotes, a duração do *cooldown* e as janelas de escuta serão definidos experimentalmente.

## 4. Identificação e armazenamento

Cada embarcação possuirá um **ID próprio**. Cada registro será identificado pela combinação **(ID do barco de origem, sequência persistente)**, preservada em todas as retransmissões. O identificador do transmissor atual será tratado separadamente.

O **horário UTC do GPS** será a referência temporal para a priorização dos registros, utilizando estimativa do relógio local previamente sincronizado quando necessário.

O armazenamento será acessado por uma **interface abstrata de datalogger**. As duas alternativas físicas permanecem em avaliação: **TV Box com Linux/SQLite** ou **microSD conectado à Heltec**.

## 5. Descarregamento nos gateways

Ao estabelecer sessão com um gateway, o barco tentará descarregar **todo o acervo armazenado**, incluindo registros recebidos de outras embarcações.

O gateway deverá armazenar os registros de forma durável e emitir **ACKs autenticados associados aos IDs efetivamente persistidos**. Somente esses registros confirmados poderão ser excluídos do datalogger do barco. Dados pendentes permanecem disponíveis para novos contatos.

Cada gateway manterá uma **fila persistente** e sincronizará os dados com o **servidor central** pela internet, de forma assíncrona. A confirmação ao barco ocorre após a persistência local no gateway, **sem depender da conclusão imediata do envio ao servidor**.

## 6. Segurança

Barcos e gateways utilizarão uma **chave pré-compartilhada (PSK)** para autenticação durante o *handshake*, mantendo seus IDs individuais. A sessão derivará uma chave temporária para **autenticar mensagens, verificar integridade e proteger contra replay**.

A primeira versão não incluirá criptografia de confidencialidade das medições nem autenticação criptográfica individual da origem de cada registro.

## 7. Pontos para validação com o orientador

- **Datalogger:** TV Box Linux/SQLite ou cartão microSD.
- **Energia:** alimentação e autonomia dos dispositivos embarcados.
- **Rádio:** revisão da Heltec V4, parâmetros LoRa e condições regulatórias aplicáveis.
- **Validação:** cenários experimentais e critérios para avaliar a comunicação.

Os intervalos de beacon e demais parâmetros temporais apresentados são **hipóteses iniciais de teste**, sujeitos a ajustes conforme o tempo no ar, a qualidade dos enlaces e o consumo energético.

---

**Detalhes técnicos e decisões complementares:** [Arquitetura](ARCHITECTURE.md) · [Protocolo](PROTOCOL.md) · [Decisões](DECISIONS.md) · [Validação](VALIDATION.md).
