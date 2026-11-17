# Primeiro PING físico — plano futuro, NÃO executado

Revisão documental: 17/11/2026. O firmware atual continua sem TX físico. Este
roteiro não autoriza emissão e não deve ser convertido em comando no boot.

## Driver SX1278: implementado e pendente

Implementado e historicamente observado: SPI, reset/probe, standby LoRa, perfil RX,
janela RX, retorno standby, escrita/leitura da FIFO TX. Não foi recebida uma
mensagem real: IRQ RxDone/FIFO RX/parser só têm cobertura de software até agora.
A FSM e o enlace A↔B são simulados, sem IRQ física TxDone, PA ou enlace irradiado.

A revisão Semtech Rev.7 descreve FIFO em standby, pedido TX, TxDone e retorno
a standby (§4.1, pp.38–39). RegIrqFlags (0x12) limpa bits escrevendo 1; TxDone é
bit 3. DIO0 pode mapear TxDone pelo RegDioMapping1 (0x40). RegPaConfig (0x09)
seleciona saída e potência; RegPaRamp (0x0A), RegOcp (0x0B) e RegPaDac (0x4D)
exigem revisão conjunta. Não confundir mapas FSK e LoRa (§6.4). Esses registradores
não foram adicionados à whitelist nem escritos nesta execução.

Plano de engenharia para um driver futuro, somente após autorização:

1. Parar RX e conferir standby. Validar perfil, montagem, comprimento (15 bytes
   inicial, contrato máximo 43), orçamento de EIRP e autorização específica.
2. Determinar caminho RF efetivamente ligado ao conector do módulo. Não supor
   PA_BOOST ou RFO a partir da capacidade máxima anunciada. Exigir esquema/revisão
   do módulo ou confirmação do fabricante. Nenhum byte de potência está aprovado.
3. Implementar configuração PA revisada e lida de volta, preservando bits
   reservados e proteção de sobrecorrente. Não usar opção de alta potência como
   padrão. Medir saída conduzida; configuração nominal não é medição.
4. Escrever FIFO em standby, conferir comprimento e ponteiro; rebobinar ponteiro
   para a base TX imediatamente antes de um envio futuro. O diagnóstico atual
   termina após readback e não serve como sequência completa de transmissão.
5. Limpar apenas IRQs consumidas/TxDone antigo antes de iniciar uma operação.
   Mapear DIO0 para TxDone e verificar leitura de IRQ na tarefa; ISR apenas
   sinaliza. Alternativa inicial: polling limitado com deadline, sem busy-loop
   prolongado. Restaurar mapeamento de RX antes de voltar a receber.
6. Um único pedido futuro de TX por operação, sem retry implícito. No TxDone,
   verificar standby, consumir flag e notificar FSM. Evento atrasado/duplicado
   não pode iniciar envio. Intervalo mínimo começa após conclusão.
7. Deadline inicial de engenharia: 500 ms para PING cujo ToA nominal é 46,336 ms;
   reavaliar por perfil e medir latência real. Deadline não é requisito legal.
   Ao expirar, cancelar, solicitar standby e verificar; estado desconhecido após
   falha SPI deve terminar a sessão com erro, sem nova tentativa automática.
8. Reset/brownout: reiniciar bloqueado, descartar operação pendente e exigir novo
   comando humano. Se SPI não confirmar estado seguro, cortar alimentação no
   procedimento de laboratório; não informar standby por valor padrão.

## Roteiro quando o responsável retornar

1. Com alimentação desligada, fotografar/identificar RA-02, antenas, conectores,
   revisão e ligações. Conferir o jumper anteriormente substituído, terra e fonte.
2. Encerrar cada pendência no [gate RF](BENCH_RA02_STAGE2B2_RF_GATE.md), com
   documentos/medições datados. Escolher conduzido, confinado ou irradiado com o
   laboratório. Conexão direta entre rádios exige cálculo e atenuação/proteção.
3. Revisar então o driver TX futuro, parâmetros e potência medidos. Novo teste
   host/build/auditoria antes de autorização específica para gravação e ensaio.
4. Reconfirmar portas físicas; configurar B apenas como receptor. Registrar
   hashes, perfil, sequência inicial e arquivos de log; limpar estatísticas.
5. Autorizar explicitamente um PING A→B, sem execução automática ao reset.
   Registrar bytes hex, ID, sequência, CRC físico, RSSI/SNR e estado final.
6. Retornar ambos a standby; repetir B→A com a mesma disciplina e receptor A.
7. Após os dois PINGs passarem, ensaio pequeno de três quadros em cada direção,
   intervalo mínimo 2 s após TxDone e sem retransmissão. Medir válidos únicos /
   envios confirmados; timeout ou contagem ambígua deve aparecer separadamente.
8. Em falha, interromper sessão, confirmar standby e encerrar; falha de confirmação
   exige desligamento assistido. Preservar logs inclusive falhas, sem preenchê-los
   com resultados simulados. O primeiro ensaio não prova alcance em campo.

## Fontes consultadas

- [Semtech SX1278 — página e datasheet oficial](https://www.semtech.com/products/wireless-rf/lora-connect/sx1278).
  O download Salesforce retornou HTML nesta sessão. Foi lido o documento da
  Semtech Rev.7/maio 2020 em [cópia distribuída pela SparkFun](https://cdn.sparkfun.com/assets/7/7/3/2/2/SX1276_Datasheet.pdf),
  §4.1/4.1.7, §5.4 e mapa LoRa §6.4; é documento do fabricante, não guia Arduino.
- [Ai-Thinker RA-02](https://docs.ai-thinker.com/en/Ra-02/index.html) e
  [Specification V1.1, hospedada pelo fabricante](https://aithinker-static.oss-cn-shenzhen.aliyuncs.com/docs/Public%20Document%20Center/LoRa/lora/Specification/Ra-02_V1.1%20Specification-20171219.pdf).
  Confirma SX1278, faixa 410–525 MHz e alimentação; a página informa 3,3 V e
  máximo 105 mA. Esses dados não confirmam a montagem específica nem potência segura.
  O caminho PA até o conector da revisão física permanece pendente.
- Normas e evidências exigidas: [gate RF](BENCH_RA02_STAGE2B2_RF_GATE.md).
