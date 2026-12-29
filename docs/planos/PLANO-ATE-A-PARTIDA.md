# Plano até a partida completa (IB15 a IB20 e idiomas)

**Data: 24/12/2026. Situação: planejamento.** O estado de cada item fica em `STATUS.md`.

**Objetivo:** no fim deste plano, a única coisa que falta é o mantenedor jogar a campanha inteira, uma vez, gravando.
Tudo que não depende dessa partida fica pronto e testado antes.

Pedido do mantenedor, repassado em 24/12/2026: terminar a remoção do legado, a remasterização e a tradução para os
mesmos idiomas do Blue Stinger, até o momento do teste do jogo completo. A IB15, que esperava confirmação, está
confirmada.

## 1. Ordem e dependências

| Ordem | Etapa | Depende de |
|---|---|---|
| 1 | IB15: remoção do legado | nada; P1 resolvida em 24/12/2026 (seção 9) |
| 2 | IB16.0 a IB16.2: gravar, reproduzir e monitorar | IB15, porque o tempo e os serviços mudam nela |
| 3 | IB17: edições Original e Remastered | IB15; IB16.0 para provar que a apresentação não muda o jogo |
| 4 | IB17-L: idiomas | IB17.0 (perfil da edição); IB17.1 para a escolha no instalador |
| 5 | IB18: Linux | IB15; repete as provas da IB17 e dos idiomas |
| 6 | IB19: mods e projeto editável | IB17-L (formato dos pacotes) |
| 7 | IB20: produto | IB17 a IB19 |
| 8 | IB16.3 a IB16.5: sessão piloto, guia e pacote da partida | todas as anteriores |
| 9 | IB16.6: **a partida** | só o mantenedor |
| 10 | IB16.7 e fechamento da IB20 (1.0) | a gravação |

A IB16 fica dividida: as ferramentas entram cedo, porque servem de portão para as etapas seguintes, e a partida fica no
fim, com o pacote final. Assim uma só gravação vale para as duas edições, para os idiomas e para o Linux.

## 2. Regras para todas as subetapas

- Uma subetapa por PR, com build limpo e testes passando no commit exato. O branch principal continua jogável.
- **Saves:** um save criado na versão publicada anterior abre na nova. Cada etapa tem esse teste.
- **Edição Original:** a imagem, o som, o ritmo e os textos em inglês continuam iguais. As referências da IB15 conferem.
- **Apresentação não muda o jogo:** menu, resolução, câmera do computador, interpolação, idioma e efeitos não alteram a
  RAM do jogo, salvo exceção listada, com motivo e teste. Cada recurso roda a rota gravada ligado e desligado.
- Toda melhoria da Remastered tem uma opção para desligar e um nível seguro. Só o nível seguro vem ligado.
- **60 imagens por segundo é obrigatório** (requisito do mantenedor de 24/12/2026: "Todos devem rodar com 60FPS"). São
  60 imagens diferentes na tela, na velocidade certa do jogo. Repetir quadro ou acelerar o jogo não conta. Os filmes
  ficam na taxa original. As regras e a prova estão na seção 5.1.
- Defeito encontrado e não corrigido entra em `STATUS.md` com dono e etapa. "Concluído com ressalva" é escrito assim.
- Testes de placa de vídeo e medidas de desempenho rodam sozinhos no PC, porque três projetos dividem a máquina.
- Nenhum texto, áudio, imagem ou código do disco entra no repositório ou no pacote (`LEGAL.md`).

## 3. IB15: remoção do legado

**Desde a IB15.5:** tudo o que o jogo executa é C++, o `Illbleed.exe` não tem interpretador e o jogo fala com os aparelhos
só por serviços com nome ou por funções em C++. Desde a IB15.5b, a rota do parque fica em 60
imagens por segundo fora das pausas de carga. O fechamento (IB15.6) está no pacote 0.15.0, e a confirmação na campanha
inteira é da IB16.

| ID | Entrega | Portão |
|---|---|---|
| IB15.1 | Referências com relógio fixo: quadro, RAM, som, vozes, ordem das interrupções e setores lidos, a cada 60 campos | duas capturas iguais; teste no CTest |
| IB15.2 | Os três trechos interpretados viram C++ gerado na instalação; interpretadores só nos testes | RAM, memória de vídeo e som iguais ao caminho anterior; zero instrução interpretada |
| IB15.3 | Produto e validação separados: `system/` no jogo, `legacy/` nos testes | o mapa do vinculador reprova se um interpretador voltar ao jogo; três testes negativos |
| IB15.4 | Tempo por eventos em vez de trabalho a cada bloco | referências iguais |
| IB15.5 | Funções da biblioteca do console em C++ (temporizador, som, controles) e serviços com nome no lugar dos acessos diretos a registradores | referências iguais com e sem cada troca; acesso fora dos serviços é detectado |
| IB15.5b | Ritmo do parque: o custo de processador estimado por bloco (20 ciclos até a IB15.5, igual para todos) deixa de causar quedas abaixo de 60 | 60 imagens por segundo nas rotas do parque; mesma duração do jogo; referências novas, com a diferença explicada |
| IB15.6 | Regressão completa, instalação pelo Builder, saves da versão anterior e pacote 0.15.0 pronto | seção 2; desempenho sem piora no parque |

**Critério de saída:**
- nenhum interpretador de CPU no executável do jogo, provado pelo mapa do vinculador;
- o jogo chega aos dispositivos só por serviços nativos com nome ou por funções em C++;
- os modelos antigos ficam só nos testes;
- regressão V3 passa antes e depois.

**Por que a IB15.5b vem antes da parte gráfica:** ela não toca em desenho e precisa estar pronta antes da gravação,
porque muda o ritmo interno que a gravação reproduz. O risco é mudar a ordem de carga e de som. Por isso ela é uma
subetapa separada, com a troca reversível até as rotas passarem.

**Ressalva já conhecida:** o código gerado do SH-4 fica. Quatro formatos de dados do console também continuam entre o
jogo e os serviços: listas de desenho, memória de vídeo, registradores das vozes e quadros do controle. Trocá-los exige
reescrever cerca de 100 funções da biblioteca da Sega. O mantenedor decidiu em 01/12/2026 deixar isso para a elevação do
código (IB19). A IB15 fecha com essa ressalva escrita, e não como "sem nenhum formato do console".

**Caminho não medido:** o jogo inteiro só será visto na partida. Um acesso que a rota não cobriu não pode encerrar a
partida. Ele é atendido pelo serviço nativo do endereço, registrado no log e cobrado na IB16.7. Só falta de código
compilado encerra o jogo, com mensagem e com a gravação preservada.

## 4. IB16: campanha completa gravada

Referências: `docs/CAMPANHA.md` e `tools/dev/campanha.py` do Blue Stinger (MIT).

**Feito:** IB16.0 a IB16.4, em [IB16-RELATORIO.md](../relatorios/IB16-RELATORIO.md).

| ID | Entrega | Portão |
|---|---|---|
| IB16.0 | `--gravar` e `--reproduzir`: a entrada efetiva do controle, a hora fixa da sessão, o resumo do estado do jogo e os saves | gravar e reproduzir igual em três repetições; entrada trocada de propósito é acusada no ponto certo |
| IB16.1 | Monitor de campanha: janela em português, sessões, cartão próprio, soma de verificação, recuperação de queda e vereditos | casos de queda, arquivo alterado, sessão sem save, cadeia quebrada e fim cortado, com o jogo de verdade |
| IB16.2 | Cobertura: arquivos, filmes, funções e serviços vistos por sessão, e lista do que nunca foi visto; detecção do fim do jogo e dos créditos; rever uma gravação com imagem e som | dois sinais independentes do fim, medidos no disco |
| IB16.3 | Sessão piloto feita pelo agente: jogo novo, salvar, fechar, continuar noutro dia, salvar, derrubar o jogo e retomar | verificação aprovada de ponta a ponta; saves normais do jogador intactos |
| IB16.4 | Guia curto em português | seguido passo a passo no pacote instalado |
| IB16.5 | Pacote final da partida, instalado e testado a partir do zip | seção 8 |
| IB16.6 | **A partida, pelo mantenedor** | créditos vistos na reprodução |
| IB16.7 | Correção do que aparecer; reprodução nas duas edições, nos idiomas e no Linux | nenhum defeito que impeça ou estrague a campanha; diferenças só numa lista aprovada |

**Uma partida só.** Estas regras evitam jogar de novo:
- cada sessão continua do último save; o que foi jogado depois dele fica gravado, mas a sessão seguinte volta ao save;
- se aparecer um defeito, o jogo é corrigido e a campanha continua do último save com a versão nova. A troca de versão
  fica registrada, e as sessões antigas são reproduzidas na versão nova;
- uma mudança que altere o ritmo do jogo no meio da campanha é evitada ou provada com as sessões já gravadas.

**O que uma partida não prova:** finais alternativos, caminhos opcionais e fases que o jogador não visitar. A IB16.2 os
lista pelo nome, e eles ficam em `STATUS.md` como não verificados.

## 5. IB17: Original e Remastered

Um só núcleo, um só código. A edição é escolhida na instalação e muda padrões e limites, nunca as regras do jogo.

**Feito:** IB17.0 a IB17.5, em [IB17-RELATORIO.md](../relatorios/IB17-RELATORIO.md).

| ID | Entrega | Portão |
|---|---|---|
| IB17.0 | Perfil da edição na instalação e nas configurações; instalações atuais viram Original sem perder nada | troca de edição preserva saves e configurações |
| IB17.1 | Instalador com escolha de edição e idioma, também pela Recomp Store | instalação limpa das duas edições a partir do zip |
| IB17.2 | Linha "PC SETTINGS" na tela OPTIONS do jogo, além do menu atual por Esc | navegação por teclado e controle; Original igual com a linha desligada |
| IB17.3 | Imagem larga de verdade: mais cenário nos lados, com menus e textos na proporção certa | cena e interface separadas em todas as telas da rota; objetos não somem nas bordas |
| IB17.4 | Suavização de bordas, filtro de texturas, sombra de contato e níveis de qualidade | opções independentes; nível seguro na placa integrada |
| IB17.5 | Texturas em alta definição por pacotes, reconhecidas pelo conteúdo | pacote de teste próprio; sem pacote, imagem igual |
| IB17.6 | Obrigatória nas duas edições: 60 por segundo onde o jogo desenha 30, com quadros intermediários. Opção no menu das duas; vem ligada na Remastered e desligada na Original | seção 5.1 |
| IB17.7 | Câmera com o analógico direito e controles modernos | estudo antes: só entra se mira, sustos e eventos funcionarem; Original intacta |
| IB17.8 | Filmes e músicas substituíveis; legenda com tamanho, contorno e fundo | fim do filme no mesmo momento do jogo |
| IB17.9 | Estabilização: memória de vídeo medida, perda da placa, troca de janela, 2 horas seguidas; desempenho em vídeo integrado e PC fraco | nenhuma queda; ritmo igual ao da Original no nível seguro; configuração mínima publicada só com base em medição |

### 5.1. Sessenta imagens por segundo

**O que o jogo desenha hoje**, medido em 24/12/2026 no código da 0.14.6. A conta é de imagens diferentes por segundo de
jogo, comparando a lista de desenho de cada quadro com a anterior. Ela não depende da placa nem da velocidade do PC.

| Situação | Imagens por segundo | O que falta |
|---|---|---|
| Animação de abertura do título | 60 | nada |
| Título parado e menu principal | 30 | nada: 60 desde a IB17.6 |
| Tela OPTIONS | 60 | nada |
| Cena da escola, feita com os modelos do jogo | 30 | nada: 60 desde a IB17.6 |
| Parque, trechos leves | 60 | nada |
| Parque, trechos pesados | 60 desde a IB15.5b (antes, 30 a 58); 46 a 50 em duas pausas de carga do próprio jogo | nada |
| Telas de estado, personagem e itens | 60 desenhadas; menos imagens diferentes quando a tela está parada | nada |
| Exploração das 6 fases | 60 | nada |
| Casa e combate (`HB03A`) e três cenas de história | 24 a 31 | nada: 48 a 60 desde a IB17.6; menos só com a imagem parada ou em cortes |
| Mapa, monitor de horror, mensagens, chefes e as outras casas e cenas | **não medido** | a partida gravada da IB16 |

- **Os 30 do título, do menu e das cenas são do próprio jogo.** Continuaram iguais com o custo de processador
  reduzido a um quarto e o desenho quase imediato. Só quadros intermediários resolvem.
- **As quedas no parque são da nossa estimativa de tempo.** Com metade do custo por bloco, a mesma rota fica em 60 o
  tempo todo, fora uma pausa de carga. O Dreamcast real não foi medido, então não se sabe se ele também caía ali.

**Regras dos quadros intermediários**
- Só na apresentação. Lógica, física, tempo, som, saves e a gravação da campanha não mudam.
- A opção existe e funciona nas duas edições (mantenedor, 24/12/2026: "Permite ligar nas duas"). O jogador liga e desliga
  no menu. Padrão: ligada na Remastered, desligada na Original. Acima de 60 fica fora por enquanto.
- Corte de câmera, teletransporte, interface, partículas e transparências têm tratamento próprio. Na dúvida, aparece o
  quadro original. No estudo, cerca de 90% dos triângulos tiveram par no quadro vizinho, com mínimo de 43%.
- A imagem do meio só existe depois que o quadro seguinte fica pronto. O atraso esperado no controle é de um campo
  (16,7 ms) nos trechos de 30. Medido na IB17.6: nenhum campo a mais, porque a imagem do meio ocupa a espera do desenho.
- Entram depois da troca da parte gráfica, para não refazer o trabalho.

**Prova**, feita nas duas edições
- tempo por quadro (mediana, 95% e 99%) em trechos leves e pesados, com a placa e a resolução informadas;
- imagens diferentes por segundo em cada situação da tabela;
- mesma duração do jogo com 30 e com 60;
- estado final idêntico com a opção ligada e desligada, na rota gravada;
- som, saves e gravação da campanha iguais com a opção ligada e desligada;
- atraso do controle com e sem a opção.

**Critério de saída:** as duas edições instalam do mesmo pacote; a Original passa nas referências da IB15; a rota gravada
dá o mesmo estado de jogo nas duas.

## 6. IB17-L: idiomas

Os do Blue Stinger: português do Brasil, inglês, espanhol, francês, russo, japonês e chinês simplificado.

**Regra legal:** o texto do jogo e as traduções dele ficam fora do repositório (`LEGAL.md`). O repositório tem as
ferramentas, os formatos e os testes com textos inventados. As traduções vão como pacotes em `mods-padrao/`, que o Git
ignora, e entram só no zip do Builder, como no Blue Stinger. Um pacote tem o texto traduzido e nenhum texto, áudio ou
imagem original: cada mensagem é achada pelo endereço e pela soma de verificação. Textos do projeto (menu, instalador,
avisos) são nossos e ficam no repositório.

| ID | Entrega | Portão |
|---|---|---|
| L0 (feita) | Formato do pacote, recuo para o inglês e escolha do idioma no menu, no instalador e na configuração | pacote ausente, errado ou de outra edição não impede o jogo de abrir |
| L1 (feita) | Mapa dos textos: mensagens, eventos, itens, menus, telas de save, textos dentro de imagens, créditos e filmes | inventário com contagem e origem; o que não puder ser trocado é listado com motivo |
| L2 (feita, em revisão) | Letras: acentos, cirílico, japonês e chinês, com fonte de licença livre | medidas e quebras de linha; nenhum texto sai da caixa |
| L3 | Português do Brasil completo, com os 4 avisos da câmera e as 11 palavras do minijogo que estão no executável | todas as telas da rota vistas; códigos especiais preservados |
| L4 | Textos dentro de imagens, redesenhados com fonte livre sobre a textura do próprio usuário | o pacote só tem o desenho novo; textura diferente da esperada fica como está |
| L5 | Legendas dos filmes e das falas sem texto na tela | tempo conferido com o som |
| L6 | Espanhol, francês, russo, japonês e chinês | mesma cobertura do português, por contagem |
| L7 | Menu, instalador, avisos e guia nos sete idiomas | nenhuma chave sem tradução |

**Revisão:** toda tradução feita por IA leva a marca "não revisada por falante nativo" no pacote, no menu e no `README`,
até alguém revisar. **Prova:** a rota gravada em inglês é reproduzida em cada idioma. Se o tamanho do texto mudar o tempo
de uma mensagem, a diferença entra numa lista com o motivo. Saves servem em qualquer idioma.

## 7. IB18 e IB19

### IB18: Linux nativo

| ID | Entrega | Portão |
|---|---|---|
| IB18.0 | Tudo compila com GCC; arredondamento do SH-4 igual ao do Windows | as referências da IB15 são iguais nos dois sistemas |
| IB18.1 | Janela, Vulkan, som, controles, saves e menu pelo SDL3 | rota jogada; saves passam de um sistema para o outro |
| IB18.2 | Builder no Linux, por linha de comando e com tela | instalação limpa a partir do disco |
| IB18.3 | Remastered, idiomas e filmes | mesmos testes do Windows |
| IB18.4 | Pacote Linux e perfil da Recomp Store | instala num sistema limpo |

**Limite real:** este PC só tem Linux dentro do Windows, sem a placa de vídeo. O teste de Vulkan numa placa de verdade
precisa de um PC com Linux ou de um Steam Deck. Isso não impede a partida, que é no Windows. A IB18 fica com essa ressalva
até alguém testar.

### IB19: mods e código editável

| ID | Entrega | Portão |
|---|---|---|
| IB19.0 | Pasta `mods\` com `mod.toml`, prioridade, compatibilidade e caminhos seguros | pacote quebrado é recusado com mensagem; sem mods, o jogo é igual |
| IB19.1 | Tipos aceitos: texturas, músicas e vozes, filmes, legendas, textos e shaders | um pacote de exemplo próprio por tipo |
| IB19.2 | Projeto exportável pelo `Illbleed-Developer`, sem dados do disco no repositório | exporta, compila e abre |
| IB19.3 | Primeiros sistemas do jogo em C++ legível, com ganchos para mods | duas evidências por função; versão nova e gerada iguais na rota |
| IB19.4 | Elevação do restante e dos quatro formatos da ressalva da IB15 | depende da campanha gravada, que mostra as funções do jogo inteiro |

A IB19.4 fica depois da partida. Reescrever funções nunca vistas em execução não teria prova.

## 8. IB20: produto e prontidão para a partida

| ID | Entrega | Portão |
|---|---|---|
| IB20.0 | Inventário de licenças de tudo que vai no pacote e avisos | nenhuma licença paga, patente ou obrigação pendente |
| IB20.1 | Instalação, atualização e remoção, pelo zip e pela Recomp Store | saves e configurações preservados em todos os caminhos |
| IB20.2 | Varredura do pacote e do histórico do Git | nenhum dado do disco nem dado pessoal |
| IB20.3 | Guias do jogador e textos da página, em português e inglês | conferidos contra o pacote |
| IB20.4 | Versão 1.0 | depois da IB16.7; publicação decidida pelo mantenedor |

**"Pronto para a partida" quer dizer, no mesmo pacote e no mesmo commit:**
1. IB15, IB17, idiomas, IB18.0 a IB18.4, IB19.0 a IB19.3 e IB20.0 a IB20.3 prontas, com as ressalvas escritas;
2. suíte completa e instalação a partir do zip aprovadas;
3. sessão piloto gravada, interrompida, retomada e verificada nesse pacote;
4. 2 horas seguidas sem queda, com imagem e som no ritmo certo, e 60 imagens por segundo pela prova da seção 5.1;
5. gravação, pasta da campanha e espaço em disco conferidos no PC do mantenedor;
6. guia em português testado;
7. lista do que só a partida pode provar.

## 9. Pendências e decisões do mantenedor

| ID | Assunto | Recomendação | O que fica parado |
|---|---|---|---|
| P1 | **Resolvida em 24/12/2026: o mantenedor autorizou a cópia.** A IB15 e a tradução em português existiam só na pasta de trabalho dele, sem commit e baseadas na 0.14.3 | Como fica: a pasta original não é alterada. O código entra em PRs pequenos, conferido de novo sobre a versão atual. Os textos traduzidos do jogo ficam fora do GitHub e entram só no pacote | nada |
| P2 | Teste de Vulkan numa placa real no Linux | Um PC com Linux ou Steam Deck, quando houver | só o fechamento da IB18 |
| P3 | Revisão das traduções por falantes nativos | Pedir à comunidade; até lá, a marca de não revisada | nada |
