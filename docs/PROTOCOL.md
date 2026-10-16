# Protocolo de encontro e sincronização — proposta v0.1

**Status:** esboço funcional; **não** é especificação binária pronta para implementação. O objetivo é discutir comportamento, contratos e garantias antes de escolher chip, taxa ou tamanho de pacotes.

## 1. Camada física e modo da rede

- Usar **LoRa ponto a ponto (raw LoRa)** como enlace de datagramas próprio. Não pressupor LoRaWAN, join de network server, classe A/B/C nem ADR de LoRaWAN.
- Um transceptor típico opera em half-duplex. Toda sessão define **quem transmite agora** e **quem escuta**.
- Começar com perfil RF compartilhado de descoberta; eventuais alterações de SF/BW/potência durante sessões exigem handshake bilateral, retorno seguro ao canal de descoberta e métricas de benefício.
- Definir banda, canal, potência, preâmbulo, SF, BW, CR e CRC físico **somente após escolher hardware e consultar requisitos de homologação e espectro aplicáveis no Brasil**. O antigo valor fixo de 915 MHz é histórico, não valor aprovado nesta revisão.
- Não presumir alcance, taxa útil ou duty cycle de um artigo voltado a floresta; validá-los no cenário fluvial.

## 2. Tipos lógicos de mensagens (nomes provisórios)

| Tipo | Finalidade | Informações mínimas |
|---|---|---|
| HELLO | Anunciar presença | versão, node_id, tipo de nó, capacidades, token aleatório |
| HELLO_ACK / SESSION_OPEN | Aceitar encontro | remetente, destino, session_id, papel de coordenação |
| INV_SUMMARY | Informar estado do inventário | geração/versão do índice, escopo, quantidade, resumo verificável |
| INV_PAGE | Enumerar candidatos por página | cursor, lista ordenada de record_id, indicador de continuação |
| WANT | Solicitar dados ausentes | IDs ou intervalo/cursor, limite de resposta |
| DATA | Transportar registro ou fragmento | record_id, metadados, conteúdo, índice de fragmento quando necessário |
| DATA_ACK | Confirmar dado aceito/persistido | session_id, record_id, resultado, janela/seq |
| TURN / FLOW_CONTROL | Alternar sentido, controlar fluxo | próximo emissor, orçamento, janela |
| SESSION_END | Informar fim consensual | razão (completo/parcial), contadores, resumo opcional |
| ERROR | Rejeição de versão, capacidade, formato ou timeout | código, contexto mínimo |

Esta lista deverá ser reduzida/normalizada após simular o tráfego. Não é necessário manter dez tipos distintos se um formato mais compacto e verificável for suficiente.

## 3. Identidade dos registros

Recomendação inicial:

- **node_id:** identificador persistente e único por embarcação; provisionamento a definir. Cada gateway fixo também terá identidade própria em domínio distinto ou com tipo de nó explícito.
- **record_id:** (origin_node_id, origin_epoch, local_sequence), ou identificador equivalente que não se repita após reset/flash.
- **captured_at:** timestamp de coleta, com informação de validade/qualidade; **nunca** usar simplesmente uptime do ESP32 como horário absoluto.
- **Campos do registro:** CO, CO₂, temperatura, latitude, longitude, estado/validade das medições, versão de schema e referências de unidades. A presença ou ausência de GPS fix/medição é representada explicitamente.
- **received_at e último retransmissor:** metadados locais, distintos dos dados imutáveis da origem. O frame LoRa transporta um `sender_node_id` (barco que transmite agora) que **não substitui** o `origin_node_id` dentro do `record_id`. Um gateway deve indexar e consultar dados por origem sem atribuir medições ao barco transportador.

Caso o identificador de origem inclua sequência persistida, deve ser definido como a contagem é recuperada sem gerar duplicatas após falha de energia. Um hash de conteúdo **isolado** não distingue duas leituras legítimas iguais.

Ordenação “mais recente primeiro” usa captured_at quando confiável; se não, aplicar política determinística de fallback (contador local, ordenação por origem, metadados de qualidade). Empates têm desempate estável.

## 4. Sessão barco–barco

1. Descoberta por beacon curto com jitter e backoff.
2. Desempate determinístico de iniciador (por exemplo, comparar IDs) para evitar dois mestres; o identificador de sessão combina identidade de ambos e nonce.
3. Iniciar **reconciliação incremental e ordenada por recência**, usando páginas pequenas do inventário e pedidos de registros em falta. Não exigir um inventário completo antes da primeira entrega útil. Igualdade de contagem **não prova igualdade de conjuntos**; resumidores probabilísticos devem ser confirmados.
4. Cada lado determina registros faltantes **por página** e começa a transferi-los sem esperar varrer todo o histórico.
5. Organizar a fila por timestamp de captura decrescente, considerando **registros de todas as origens**, sem dar prioridade especial a dados do próprio barco.
6. Solicitar e transmitir registros ausentes, alternando sentidos em rodadas limitadas.
7. Receptor valida frame, verifica record_id, persiste de modo idempotente e envia DATA_ACK correspondente.
8. Após ACK **de outro barco**, transmissor marca “par conhece registro” como otimização **apenas para aquela sessão**. **Preserva o registro local; a remoção é permitida somente por confirmação válida de um gateway terrestre**, conforme a política de retenção.
9. Se o sinal desaparecer, encerrar localmente após timeout e retornar à descoberta. Um contato futuro realiza nova reconciliação; não precisa restaurar sessão antiga pelo mesmo ID.

### Consistência e ACK

**Entrega no enlace** não equivale a **persistência no destino**. Se o armazenamento confiável não estiver disponível, o nó deve indicar falta de capacidade/erro e não responder com ACK de persistência. Um ACK extraviado pode provocar reenvio; a inserção deve ser idempotente.

Não afirmar “exactly-once delivery” por rádio. O objetivo é transmissão com repetição quando necessário e **efeito de armazenamento lógico uma vez por record_id**, desde que a camada persistente respeite o contrato.

### Igualdade de bases e escopo

Para afirmar “sincronizados”, é necessário definir **qual conjunto** é comparado (por exemplo, todo histórico retido, não somente últimas 100 amostras) e lidar com novos registros sendo gerados durante a sessão. Sugestão para MVP: congelar a visão inicial de inventário com watermark/versionamento, finalizar esse conjunto e tratar novos dados no contato seguinte ou em rodada adicional.

## 5. Prioridade, justiça e interrupções

“Mais recente primeiro” deve valer nos **dois sentidos**, não significa que A transmite toda sua fila antes de B iniciar.

Proposta de agendamento: TURN com orçamento pequeno de N registros ou X segundos (variáveis experimentais), alternando A → B e B → A para que **ambos tenham chance de entregar os registros recentes mesmo em contatos muito curtos**. A duração real do encontro **não pode ser conhecida antecipadamente**, portanto nenhuma fase pressupõe X segundos disponíveis; N/X são apenas limites locais de turno. Os dados mais recentes precedem os antigos. Caso registros históricos deixem de avançar sob tráfego recente contínuo, documentar o conflito de objetivos e discutir uma política explícita com o orientador; nenhuma quota para antigos é aprovada automaticamente.

Se há três ou mais barcos, MVP mantém **uma sessão por transceptor**; os demais aguardam; colisões de beacons e starvation de pares devem ser medidos.

## 6. Gateway: upload com confirmação

O gateway é um **nó fixo em terra firme** (porto, vila ou localidade estratégica) **com conectividade à internet**, podendo compartilhar informações com gateways remotos sem limite de distância do LoRa. O objetivo da sessão LoRa é **descarregamento de todo o acervo disponível**, não apenas registros que o barco criou. Ele divulga perfil próprio no HELLO. No encontro:

- barco anuncia de forma incremental seu inventário de **todos os registros disponíveis**, próprios e de terceiros, começando pelos mais recentes; a identidade de origem de cada medição é imutável e não se confunde com a identidade do barco transportador;
- gateway solicita registros faltantes e responde ACK **após armazenamento durável**. Para permitir exclusão, a confirmação deve estar inequivocamente vinculada à identidade do gateway, sessão e `record_id` (ou conjunto exato de IDs);
- barco pode registrar recibos de gateway para não reenviar desnecessariamente; a sessão só sinaliza **descarregamento completo** se o gateway confirmar todos os registros previstos no conjunto sincronizado; encontros interrompidos produzem descarregamento **parcial**, que será retomado;
- o gateway atua principalmente como **coletor**, sem exigir troca bilateral de todos os dados com a embarcação na fase inicial;
- **Política de retenção preferida:** cada registro próprio ou recebido de terceiros pode ser removido localmente **após ACK válido de persistência no gateway**; um contato interrompido nunca autoriza exclusão dos registros que ficaram sem confirmação. O protocolo deve expor eventos de confirmação para uma camada futura de armazenamento, sem implementar TV-Box agora.
- **Recuperação:** se um ACK se perder, o barco mantém o registro e pode retransmiti-lo; o gateway responde de modo idempotente quando já o armazenou. Se faltar energia após o ACK, a lógica de estado/limpeza deve garantir que somente registros previamente confirmados sejam eliminados.
- **Prevenção de reaquisição:** depois de apagar o corpo de um registro, outro barco ainda pode tentar retransmiti-lo. Avaliar índice/recibo compacto dos IDs confirmados, com retenção limitada, de modo que o histórico apagado não volte a consumir armazenamento desnecessariamente.
- **Gateways conectados pela internet:** o compartilhamento entre G1 e G2 é um requisito; propõe-se consolidar ambos em um serviço central. A sincronização pela internet será assíncrona e confiável. A remoção local do barco depende do ACK de persistência durável de um gateway autorizado, não do resultado imediato do envio à nuvem. Na ausência de armazenamento confiável e recuperação de fila no gateway, não emitir ACK que autorize exclusão.

Um ACK sem identidade confiável de gateway, `session_id` e `record_id` válido (ou lista exata de registros confirmados) não autoriza marcar “entregue” **nem excluir dados**. ACK barco↔barco nunca produz exclusão.

### Dois níveis de confirmação (conceito; integração futura)

1. **ACK LoRa gateway → barco:** prova que os `record_id` especificados foram persistidos de forma durável no gateway; pode autorizar exclusão da cópia no barco conforme a política aprovada.
2. **Confirmação internet servidor central → gateway:** prova ingestão/deduplicação na base compartilhada; permite ao gateway avançar sua fila de sincronização durável. Não pode ser presumida a partir do ACK LoRa.

Requisito de segurança: se a internet estiver indisponível no momento do encontro, o gateway só deve reconhecer dados se puder retê-los de modo íntegro até conseguir sincronizá-los. Caso contrário, deve sinalizar indisponibilidade para não provocar perda do único exemplar.

## 7. Enquadramento e versão

Requisitos para o frame binário futuro (formato exato aberto):

- marcador/versão de protocolo e tipo;
- node_id origem do frame, destinatário ou broadcast;
- session_id e número sequencial do frame;
- payload_length validado e corpo por tipo;
- integridade no enlace (CRC de rádio e, se necessário, checksum da aplicação);
- parsing explícito com ordem de bytes e limites, sem enviar uma struct de C diretamente na memória;
- compatibilidade de versões e comportamento ao encontrar nó incompatível;
- controles mínimos de autenticidade/replay conforme análise de ameaça.

Não adicionar floats em memória e padding de compilador diretamente ao pacote de RF; especificar unidades e codificação de números inteiros escalonados ou outro esquema portátil. Não colocar comandos de armazenamento/TV-Box no frame de rádio.

**Payload / fragmentação:** só decidir após calcular tamanho real dos registros e overhead do protocolo. O SX127x/SX126x possuem limitações de payload/fifo e o limite prático pode ser inferior ao máximo nominal. Se necessário, fragmentar com índices e reagrupamento validado, nunca assumir que uma amostra completa cabe em um frame.

## 8. Controle de tempo e energia

Mensurar tempo no ar por formato de frame e parâmetros de RF; o timeout precisa incluir ToA, virada TX→RX, latência de persistência e margem para interferência. Backoff randomizado reduz colisões; não elimina o problema de nó oculto. A duração e periodicidade dos beacons dependerão do perfil energético: RX contínua pode ter impacto relevante na bateria.

Selecionar configuração RF inicialmente **fixa** e conservadora; criar coleta de RSSI, SNR, PDR, ToA e energia estimada/medida para comparar posteriormente adaptação, sem implementar LoRaBB como requisito agora.

## 9. Segurança e confiança

- Escolher como node_id e identidade do gateway serão provisionados/verificados.
- Um beacon/ACK malicioso pode inundar armazenamento ou causar falsa confirmação de upload. Não assumir autenticidade pelo ID legível.
- Prever limite de taxa, limite de sessão, validação de tamanho e deduplicação antes de persistir.
- Avaliar autenticação criptográfica de frames, proteção anti-replay e privacidade de localização. Criptografia não é sinônimo de integridade/autenticidade.
- Documentar estratégia de chaves antes de testes em campo com dados reais.

## 10. Próximas decisões obrigatórias

Ver [DECISIONS.md](DECISIONS.md): modelo exato de ESP32/rádio; origem do timestamp; taxa de geração; **densidade de encontros** (não uma duração mínima previsível); política de retenção; perfil RF legal; confiabilidade de armazenamento; modelo de identidade e segurança. Gateway fixo, upload de registros próprios e de terceiros, e ordem recente → antiga estão confirmados.

## 11. Alerta de pesquisa

O trabalho de Moreira et al. (SBCUP 2026) investiga **adaptação de parâmetros físicos LoRa**, não a camada de descoberta/DTN. Seus dados podem inspirar o plano de medição e uma evolução futura, mas não constituem validação do protocolo aqui descrito.
