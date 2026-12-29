# IB17-L: idiomas do jogo

**Situação: L0 e L1 aceitas; L2 em PR para revisão, sem versão nova.** L3 a L7 não começaram. O mapa da L1 está em
[IB17-L1-MAPA.md](IB17-L1-MAPA.md). Base da L0: `main` em `51e08fa` (0.15.5), 29/12/2026.

## L0: pacote, volta para o inglês e escolha do idioma

### 1. Objetivo e escopo

Preparar o caminho dos idiomas: o formato do pacote, a escolha no menu, no instalador e em `configuracoes.toml`, e a garantia de
que um pacote ausente, errado ou de outra edição não impede o jogo de abrir.

**O jogo continua em inglês.** O pacote é achado, conferido e contado, mas os textos dele ainda não vão para a tela. Isso é
trabalho da L2 (letras) e da L3 (português). O menu e o instalador dizem isso. Nenhum pacote de verdade existe ainda.

### 2. Arquivos alterados

- `native/language_packs.*` (novos): os sete idiomas, a procura dos pacotes, a leitura dos textos e a conferência com o disco.
- `native/toml_text.*` (novos): a leitura de `configuracoes.toml` que já existia, e a troca de um único valor sem mexer no resto.
- `native/game_settings.*`: a chave `[idioma] jogo`. `app/settings_menu.*` e `app/illbleed_main.cpp`: a linha **Idioma do jogo**.
- `builder/`: a lista na janela, `--idioma-jogo` na linha de comando, a cópia dos pacotes e o cuidado com eles na atualização.
- Testes: `language_packs` (novo), `game_settings`, `builder_choices` e `install_package`.
- `mods-padrao/README.md` (novo): o formato, para quem prepara um pacote. `LEGAL.md`, `README.md`, `STATUS.md` e o plano.

### 3. Evidências e decisões

- **O pacote não tem o texto original.** Cada tradução traz o endereço da mensagem e a soma de verificação dos bytes dela no disco.
  Se a soma não bate, aquela mensagem fica em inglês e as outras seguem.
- **A leitura curta das mensagens** olhou só a estrutura, para o endereço servir de verdade: 17 arquivos `.MEB` com 306 mensagens,
  cada um com uma contagem, uma tabela de posições e mensagens em índices da fonte do próprio jogo. Créditos e alguns textos do
  programa ficam em outros lugares, por isso há uma segunda forma de endereço. O mapa completo é a L1.
- **Os textos do jogo não são lidos nem alterados na memória.** O pacote é lido ao lado do jogo. Saves e gravações não guardam o idioma.
- **A escolha é respeitada mesmo sem o pacote:** o jogo abre em inglês, o menu diz o motivo e, se o pacote aparecer, ele vale.
- **Atualização:** o pacote que vem na versão nova substitui o de mesmo idioma; os que só o jogador tem ficam.
- **O instalador muda só a linha do idioma** em `configuracoes.toml`. Comentários e outras opções ficam como estavam. Sem escolha na
  linha de comando, nada muda.
- **Marca de tradução não revisada:** aparece no instalador e no menu, a menos que o pacote diga `revisado = true`.
- **Proteções na leitura:** limite de tamanho, UTF-8 válido, endereço sem saída da pasta do disco e no máximo oito avisos por lista no
  registro. O texto nunca vai para o registro.
- **O perfil do RecompLauncher não mudou.** Sem nenhum pacote publicado, uma opção lá só confundiria. Entra com o primeiro pacote.

### 4. Testes executados

Só o que esta mudança toca. **A suíte completa não rodou.**

| O que rodou | Por quê | Resultado |
|---|---|---|
| `language_packs` | pacote bom, ausente, ilegível, grande demais, de outra edição, de formato novo e com outro nome; linhas ruins; mensagem diferente no disco | passou |
| `game_settings` | a opção é salva e lida, e a linha do menu em cada situação | passou |
| `builder_choices`, `install_package` | a cópia dos pacotes, a escolha no instalador e a atualização | passaram |
| `native_files`, `native_saves` | usam a mesma biblioteca | passaram |
| Instalação nova pelo Builder, com o compilador portátil e `--idioma-jogo pt-BR` | é o caminho do jogador | instalou; copiou os 2 pacotes que servem à edição e avisou sobre os 3 recusados |
| O Builder de novo por cima, sem escolher idioma e sem um dos pacotes | é a atualização | o pacote que só existia no jogo ficou; `configuracoes.toml` igual byte a byte, com o comentário |

Jogo instalado, aberto até o menu principal na RTX 5080, com pacotes de **texto inventado**. Todos fecharam sem erro.

| Idioma escolhido | Pacote | Abriu | O que o registro diz |
|---|---|---|---|
| português | bom, com uma linha a mais que não existe no disco | sim | 306 textos aceitos, 1 recusado |
| português, na Remastered | o mesmo | sim | o mesmo; a imagem da edição continuou a dela |
| japonês | todas as somas erradas | sim | inglês, o pacote não serve |
| espanhol | de outra edição do jogo | sim | inglês, com o motivo |
| francês | de um formato mais novo | sim | inglês, com o motivo |
| russo | lixo binário | sim | inglês, com o motivo |
| português | sem a pasta `idiomas` | sim | inglês, não há pacote |

O menu foi visto em 640x480, com a troca de idioma pelas setas, e os avisos cabem. A janela do instalador foi vista em português com os
pacotes e sem nenhum; em inglês e sobre uma instalação sem o pacote, só os itens da lista foram conferidos.

**Não rodou:** a suíte completa, o ROG Ally, o RecompLauncher, uma placa AMD, a instalação pelo botão da janela (só pela linha de
comando) e o menu do jogo em inglês na tela (os textos passaram por teste).

### 5. Riscos e limitações

- Quem instalar um pacote feito à mão ainda não vê nada mudar no jogo. O menu avisa.
- Se o jogador editar à mão o pacote que veio na versão, a próxima atualização troca o arquivo pelo novo.
- O sentido de cada código dentro das mensagens ainda não é conferido no pacote. Isso depende da L1.

### 6. Dados privados não versionados

Pacotes inventados, instalação de teste e capturas ficam em `tmp/l0/`. As capturas têm imagens do jogo e não entram no repositório.
Nenhum arquivo, save ou configuração do dono foi tocado.

### 7. Critérios de saída

- [x] Pacote ausente, errado ou de outra edição não impede o jogo de abrir.
- [x] Escolha no menu, no instalador e em `configuracoes.toml`.
- [x] Nenhum texto do jogo nem tradução no repositório.
- [x] Revisão do PR.

### 8. Próximos passos

Depois da revisão, a L1: o mapa de todos os textos, com contagem e origem.

## L2: letras, troca dos textos e medidor

### 1. Objetivo e escopo

Mostrar na tela o texto de um pacote, com acentos, cirílico, japonês e chinês, sem sair da caixa e sem mudar o inglês. Nenhuma
tradução foi feita: tudo aqui foi provado com **texto inventado**. Base: `main` em `f848c5f`.

Fora desta etapa: as 9 legendas de `INDA1` e `INDA2`, as 11 palavras do minijogo, a `FORM033`, os créditos e as imagens.

### 2. Como funciona

O programa lê o pacote ao abrir, monta na memória os arquivos do disco com os textos novos e os entrega ao jogo no lugar dos
originais. Os arquivos do jogador não mudam. Se um arquivo não servir, só ele fica em inglês. Sem pacote, nada é montado e o
jogo lê os bytes do disco.

- `native/game_text.*` (novo): letras, códigos, medida e montagem dos arquivos.
- `runtime/.../file_disc.*`: a troca de arquivos na memória, inclusive quando o tamanho muda.
- `app/`: liga o pacote no jogo, nas gravações e no menu. O menu avisa que a troca vale quando o jogo abrir de novo.
- `tools/idiomas/`: `fazer_letras.py` desenha as letras e `medir_textos.cpp` mede.

### 3. Evidências e decisões

**Letras.** Uma letra que o disco já tem é sempre a do disco. As outras ocupam posições que nenhuma mensagem em inglês usa.

| Escrita | Letras novas no teste | Páginas da fonte | Cabe nas 126 posições livres da última página |
|---|---:|---:|---|
| Português | 19 | 11 | sim |
| Espanhol | 14 | 11 | sim |
| Francês | 23 | 11 | sim |
| Russo | 62 | 11 | sim |
| Japonês, com as 1.240 letras do texto japonês do disco | 1.240 | 11 | não; usa também posições de letras japonesas que o inglês não mostra |
| Chinês, com 1.750 letras | 1.750 | 15 | não; precisa de 4 páginas novas |

- **Acentos:** a letra acentuada é a do disco do jogador com o sinal por cima, montada na memória. O estilo fica igual ao original
  e nenhum desenho do jogo entra no pacote.
- **Quantas páginas cabem de verdade: 16.** O código tem 7 bits de página, mas o limite é a memória: o jogo reserva `0x70000` bytes
  (458.752) para a fonte. As 11 páginas originais têm 32.800 bytes cada. As novas usam o formato comprimido do console, com 18.464
  bytes cada, e 5 delas somam 453.216. São até 1.930 letras novas. O teste de 15 páginas rodou no código do jogo.
- **Largura:** o avanço é fixo por mensagem, como no original: 30, ou 15 com `0x8F`. Letras latinas e cirílicas usam `0x8F` e
  desenho estreito; ideogramas usam a largura cheia. Letras como "i" e "l" ficam com espaço dos lados, igual ao inglês original.
  Se uma tradução pedir ajuste, `0x86` pode mudar o avanço antes de cada letra, com 3 bytes por mudança. Não foi preciso, e o
  inglês não muda.
- **Espaço dos arquivos:** o jogo reserva um tamanho para cada arquivo de mensagens. O leitor de diários é o mais apertado: 32.452
  dos 32.768 bytes já em inglês. Quando falta espaço, trechos repetidos são guardados uma vez e chamados com `0x8D`. No teste mais
  cheio em português, 35 trechos repartidos bastaram.
- **Risco para o chinês e o japonês:** cada letra ocupa 2 bytes, como no inglês, e o texto traduzido costuma ter menos letras. No
  teste com 1.750 ideogramas, feito para encher tudo, o leitor de diários não coube e ficou em inglês. A L6 mede com o texto real.
- **Medidor:** `ib-medir-textos` roda sem abrir o jogo. Ele segue as contas de `0x8C01F6C6` e `0x8C01F818`, com escala, avanço,
  altura, meia largura e trechos inseridos, e compara com a maior mensagem original da mesma tela. Confere também as 224 letras
  por página, os 64 bytes dos trechos de `0x8C` e o tamanho de cada arquivo.
- **Gravações:** com pacote ativo, a gravação guarda o idioma e a identidade dos textos, e só é repetida com o mesmo pacote. A de
  inglês continua igual à de antes. Uma versão antiga recusa a gravação feita com pacote. Saves servem em qualquer idioma.

**Correções no mapa da L1.** `0x8D` procura na tabela em uso, não sempre no `HREG`. E os 4 avisos do modo da câmera ("AUTO FOLLOW
CAMERA" e os outros) estão no executável: continuam em inglês mesmo com pacote, e a troca fica para a L3.

**Fonte:** Noto Sans e Noto Sans CJK, SIL OFL 1.1, que permite redistribuir o desenho gerado com o aviso junto. Origem, soma e
textos da licença em [`third_party/fonts/noto`](../../third_party/fonts/noto/README.md).

### 4. Testes executados

Só o que esta mudança toca. **A suíte completa não rodou.**

| O que rodou | Por quê | Resultado |
|---|---|---|
| `game_text` (novo) | letras, códigos, medida, limites e montagem dos arquivos, com dados inventados | passou |
| `port_boundaries` | a troca de arquivos; **sem pacote, o jogo recebe os mesmos bytes** | passou |
| `language_packs`, `native_files` | endereços novos e leitura do pacote | passaram |
| `session_file`, `campaign_record`, `campaign_guide` | gravações com e sem pacote | passaram |
| `game_settings`, `builder_choices`, `install_package` | menu, instalador e cópia dos arquivos novos | passaram |
| Medidor nos 6 pacotes de teste, com 2.080 mensagens cada | nenhum texto sai da caixa | 0 não cabem, 0 recusadas |

**O inglês não muda.** A mesma rota, do portão ao save, foi gravada com uma versão anterior do programa (0.15.3) e com este, os dois sem pacote. Os
arquivos de gravação são iguais, menos a linha da versão, e os saves são iguais byte a byte. A gravação antiga, repetida no programa
novo, deu "reproducao igual" nos 5.427 campos. Uma gravação com português também deu igual com o pacote, e foi recusada
com o motivo sem ele.

**Jogo aberto**, na RTX 5080 com Vulkan e sem som, com uma amostra de cada escrita:

| Escrita | Mensagem de tela (Banco) | Legenda de cena (abertura) | Aviso (balcão do Banco) |
|---|---|---|---|
| Português | certa | certa, mas só pelo teste sem janela | certo |
| Espanhol | certa | certa | certo |
| Francês | certa | certa | certo |
| Russo | certa | certa | certo |
| Japonês | certa | certa | certo |
| Chinês | certa | certa, mas só pelo teste sem janela | certo |

A posição 2 das legendas, que na L1 ficou só pela leitura do código, está provada: preenchida, a legenda aparece no tempo da fala.
O aviso do estúdio de foto também foi visto. No menu, a linha do idioma e a dica apareceram certas em japonês e em russo.

**Não rodou:** a suíte completa, o ROG Ally, uma placa AMD, uma instalação nova pelo Builder, o RecompLauncher, a campanha inteira e as outras
telas com texto (só medidas). O desempenho não foi medido.

### 5. Riscos e limitações

- O medidor compara com a maior mensagem original da mesma tela. Isso é seguro, mas pode recusar um texto que ainda caberia.
- O nome dos personagens na abertura é uma imagem e pode ficar por cima de uma legenda de duas linhas. A L3 deve encurtar essas legendas.
- O programa não impede que uma linha japonesa ou chinesa comece com ponto final. Quem traduz escolhe a quebra; a L6 deve conferir.
- **Defeito antigo, não corrigido aqui:** ao sair de algumas telas 2D em tela larga, aparece por um instante uma faixa de pontos coloridos
  na lateral direita. A 0.15.3 em inglês também mostra, na mesma tela.

### 6. Dados privados não versionados

Pacotes inventados, fontes baixadas, compilação e capturas ficam em `tmp/l2/`. As capturas têm imagens do jogo e não entram no
repositório. Nenhum arquivo, save ou configuração do dono foi tocado.

### 7. Critérios de saída

- [x] Acentos, cirílico, japonês e chinês na tela, com fonte de licença livre.
- [x] Medidas e quebras de linha conferidas; nenhum texto de teste sai da caixa.
- [x] Sem pacote, o inglês não muda.
- [ ] Revisão do PR.

### 8. Próximos passos

Depois da revisão, a L3: português completo, com os 4 avisos da câmera e as 11 palavras do minijogo trocados pelo port.
