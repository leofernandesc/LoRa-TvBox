# Revisão do repositório anterior — notas de migração conceitual

**Fonte:** https://github.com/danilo-uea/tv-box_baniwa  
**Arquivos inspecionados:** Dispositivos/01-Transmissor/01-Transmissor.ino, Dispositivos/02-Intermediarios/02-Intermediarios.ino, Dispositivos/03-Receptor/03-Receptor.ino, Prompt IA.txt, serial_tvbox_python/tvbox.py.

## 1. O que o protótipo anterior faz

- Três sketches Arduino com papéis distintos: transmissor cria mock de temperatura/umidade/GPS; intermediário recebe e encaminha; receptor armazena ao final.
- LoRa transmitido como struct binária empacotada, com frequências/pinos de placa fixos e LoRa.h.
- ACK de próximo salto aciona a remoção de pendentes no transmissor/intermediário.
- Comunicação USB/serial com script Python e SQLite da TV-Box para pendências e deduplicação.
- Fila FIFO de pendentes, com envios repetidos em busca de próximo salto e registro final.
- O arquivo Prompt IA.txt explicita arquitetura “transmissor → intermediários → receptores”, diferente da nova orientação.

## 2. Incompatibilidades com a arquitetura pretendida

| Aspecto antigo | Problema novo | Correção conceitual |
|---|---|---|
| Transmissor não recebe dados alheios | Barcos precisam trocar ambos os sentidos | Nós móveis simétricos |
| Intermediário é só encaminhador | Barcos carregam registros por longos períodos | Replicação e armazenamento de registros próprios e alheios |
| ACK elimina pendente | Pode apagar a única cópia transportável de dados | **ACK entre barcos não autoriza apagar**; apenas ACK autenticado e durável do gateway autoriza excluir registro confirmado |
| FIFO busca esvaziar fila | Professor quer recentes primeiro | Prioridade recente→antigo; **envio direto em pequenos lotes**, sem inventário obrigatório no baseline |
| Mensagem única DATA/ACK | Falta descoberta, autenticação, controle de sessão e turnos | Protocolo de encontro explícito, com handshake PSK e gateway prioritário |
| Tempo do mock vindo de millis() | Uptime não é horário de captura absoluto | Timestamp com fonte/validade |
| Formato único raw struct C/Python | Fragilidade de versão, endianness e schema | Frame versionado e serialização explícita |
| Campos de temperatura/umidade | Novos parâmetros incluem CO e CO₂ | Schema de amostra a definir |
| Pinos/radio Arduino hard-coded | Nova placa de referência **Heltec LoRa V4 com SX1262** | Driver ESP-IDF abstraído; pinagem depende da revisão exata |
| ACK de próximo salto prova apenas recepção | Não assegura entrega final ao gateway | Confirmação específica e durável no gateway |

## 3. Ideias aproveitáveis

IDs de origem e sequência, ACKs vinculados a registro, deduplicação idempotente, uso de armazenamento não volátil, simulação de sensores, logs e preocupações com reconexão. **A TV Box com Linux/SQLite permanece candidata a datalogger**, em comparação com microSD; a escolha não está fechada. O baseline novo prevê deduplicação **assíncrona** no armazenamento e **nenhum inventário inicial obrigatório** entre barcos. Reutilizar **conceitos**, não o pacote binário nem a estrutura de papéis.

## 4. Segurança do legado

O repositório público antigo contém um arquivo de notas com **credenciais em texto claro**. Não importar esse arquivo nem transcrever seus segredos. Se qualquer credencial ainda estiver ativa, **rotacionar e remover dos ambientes expostos**; apagar o arquivo atual não apaga automaticamente o histórico Git.

## 5. Resultado

O protótipo anterior comprova uma integração básica de rádio, serial e armazenamento para demonstração, mas não representa a DTN simétrica de encontros. Este repositório reinicia a camada de comunicação a partir de requisitos, preservando o legado apenas como referência histórica.
