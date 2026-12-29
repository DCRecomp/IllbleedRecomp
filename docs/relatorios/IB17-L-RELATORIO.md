# IB17-L: idiomas do jogo

**Situação: L0 em PR para revisão, sem versão nova.** Base: `main` em `51e08fa` (0.15.5), 29/12/2026. L1 a L7 não começaram.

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
- [ ] Revisão do PR.

### 8. Próximos passos

Depois da revisão, a L1: o mapa de todos os textos, com contagem e origem.
