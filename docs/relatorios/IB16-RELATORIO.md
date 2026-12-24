# IB16: campanha completa gravada

**Situação: em andamento.** A etapa sai em PRs pequenos, um por subetapa do
[plano até a partida](../planos/PLANO-ATE-A-PARTIDA.md).

| Subetapa | Situação |
|---|---|
| IB16.0 Gravar e reproduzir uma sessão | feita (24/12/2026) |
| IB16.1 Monitor de campanha | feita (24/12/2026) |
| IB16.2 Cobertura e fim do jogo | feita (24/12/2026) |
| IB16.3 Sessão piloto | feita (24/12/2026) |
| IB16.4 Guia curto | feita (24/12/2026) |
| IB16.5 Pacote da partida | pendente |
| IB16.6 A partida, pelo mantenedor | pendente |
| IB16.7 Correções | pendente |

## IB16.0: gravar e reproduzir uma sessão

### 1. Objetivo e escopo

Guardar tudo o que o jogador faz numa sessão e provar depois, sem jogador e sem janela, que o jogo faz a mesma coisa.
É a base da partida gravada e o portão das mudanças de apresentação (IB17) e de idioma (IB17-L).

- `Illbleed.exe --gravar PASTA`: joga normalmente e grava. A sessão usa saves próprios, dentro da pasta.
- `Illbleed.exe --reproduzir PASTA`: joga de novo sozinho e compara campo a campo. Sai com 0 (igual), 1 (diferente, com o
  campo e a leitura do controle) ou 2 (não deu para reproduzir).

### 2. Arquivos alterados

- `runtime/include/ib/port/session.hpp`, `runtime/src/session.cpp`: o formato do arquivo, a leitura e a escrita.
- `system/machine/session_run.hpp/.cpp`: o resumo do estado do jogo, a gravação e a reprodução.
- `app/illbleed_main.cpp`: as duas opções. O jogo sem elas segue o mesmo caminho de antes.
- `tests/unit/session.cpp` (`session_file`) e `tests/integration/ib16_session.cpp` (`ib16_session_replay`).

### 3. Evidências e decisões

- **O que fica gravado.** Cada mudança do controle, pelo número da leitura que o jogo fez; a hora em que o console
  ligou; a identidade do disco, da flash e do cartão iniciais; cada gravação do cartão; e como a sessão terminou.
- **Só a hora de ligar vem do computador.** Dentro do jogo o tempo é contado em ciclos. Por isso basta fixar essa hora
  e repetir o controle. Abrir o menu ou perder quadros não muda a gravação.
- **Resumo do estado.** A cada campo entram no resumo o controle, o tempo, os registradores e 1/60 das memórias
  principal e de som. Em um segundo a memória inteira é conferida. Uma diferença só na memória pode, então, ser acusada
  até um segundo depois.
- **As imagens ficam fora.** Elas dependem da placa de vídeo. A reprodução não desenha nada e sai igual à sessão
  desenhada pelo Vulkan e à desenhada por software. Se o jogo lesse uma imagem de volta, a reprodução acusaria.
- **Um campo é uma volta do laço da janela.** No início do jogo, um passo longo atravessa mais de um campo da tela. A
  primeira versão do teste contava de outro jeito e acusava uma diferença falsa no campo 173. A contagem agora está em
  uma função só (`runField`), usada pelo jogo, pela gravação e pela reprodução.
- **Queda do jogo.** O arquivo é gravado a cada segundo de jogo. Uma linha pela metade no fim é descartada, e a sessão
  é lida como interrompida.
- **O compilador não muda o jogo.** Uma gravação feita com o Visual Studio sai igual na instalação com o compilador
  portátil, e a feita na portátil sai igual nas duas. O jogador pode usar qualquer uma.
- **Nada é sobrescrito.** Uma pasta que já tem gravação é recusada. Os saves normais do jogador não são lidos nem
  alterados.
- **Sem código de terceiros.** O formato e o programa são próprios. A ideia de campanha com cartão próprio vem do Blue
  Stinger (MIT).

### 4. Comandos e resultados

```
session_file                         -> ok (formato, linha cortada, números inválidos, ordem, arquivo existente)
ib16_session_replay (1500 campos)    -> ok, 47 s
  três repetições e uma desenhada por software        -> iguais, 1500 campos
  controle uma leitura mais tarde / outro botão       -> acusado no campo 889, o esperado
  resumo alterado                                     -> acusado no campo 1493, o esperado
  outra hora de ligar                                 -> acusado no campo 1
  save que não houve / outro conteúdo / não anotado   -> acusados nos campos 100, 360 e 360, os esperados
  outro cartão no fim                                 -> acusado depois do último campo
  gravação cortada ao meio                            -> igual até o último segundo completo (720 campos)
  outro cartão no início                              -> recusado antes de começar
Illbleed.exe --gravar (40 s, menu, F5) -> 2426 campos; --reproduzir três vezes: igual, 15 a 16 s cada
Illbleed.exe morto no meio             -> interrompida; igual nos 2220 campos gravados
o próprio jogo pede para sair          -> fim "jogo"; igual, com a mesma saída
gravação real com um botão trocado     -> acusada na leitura 968, a que foi trocada
linha estranha, pasta sem gravação, opção sem pasta -> recusadas com o motivo, código 2
--gravar numa pasta já usada           -> recusada; arquivo intacto
rota do parque, 7000 campos (117 s de jogo) -> igual, 78 s com o PC ocupado
instalação com o compilador portátil   -> reproduz igual as gravações feitas com o Visual Studio, e o contrário também
```

### 5. Comparação com a referência

A gravação custa de 0,04 a 0,06 ms por campo, 0,4% do tempo de um quadro a 60 por segundo. O arquivo cresce cerca de
8,5 bytes por campo: perto de 2 MB por hora de jogo.

### 6. Riscos e limitações

- **Nenhuma rota faz o próprio jogo gravar no cartão.** No teste, a escrita no cartão é simulada de fora, igual na
  gravação e na reprodução. O save feito pelo jogo é da sessão piloto (IB16.3).
- **A maior sessão testada tem 117 s de jogo.** Horas de jogo são da IB16.3 e da partida.
- A reprodução prova que o jogo se repete, não que ele está certo. Os defeitos aparecem na partida e na lista da IB16.7.
- Uma gravação só vale para a versão com o mesmo ritmo de tempo. Outra configuração de ritmo é recusada; uma mudança que
  altere o jogo é acusada como diferença.
- A reprodução não toca som nem mostra a imagem. Rever uma sessão com imagem e som é da IB16.2.
- Linux é da IB18.

### 7. Dados privados não versionados

As gravações e instalações de teste (`tmp/rel160/`). Uma gravação não contém textos, sons nem imagens do jogo, só botões,
números e somas, mas a pasta dela tem os saves da sessão.

### 8. Critérios de saída

- [x] Gravar e reproduzir igual em três repetições, no teste e no `Illbleed.exe`.
- [x] Entrada trocada de propósito acusada no ponto certo.
- [x] Saves normais do jogador intactos.

### 9. Próximos passos

IB16.1: o monitor de campanha, com janela em português, sessões ligadas pelo save, cartão próprio, soma de verificação e
recuperação de queda.

## IB16.1: monitor de campanha

### 1. Objetivo e escopo

Uma janela em português para jogar a campanha inteira, em quantas sessões forem precisas, com tudo gravado e conferido.

- `Illbleed.exe --campanha`: abre o monitor. Botões: jogar e gravar, conferir tudo, parar, abrir a pasta, nova campanha
  e ajuda. `--teste` separa as campanhas de teste, que nunca são aprovadas. `--pasta PASTA` muda onde elas ficam.
- `Illbleed.exe --verificar-campanha PASTA`: a mesma conferência sem janela. Sai com 0 (tudo igual), 1 (há problemas) ou
  2 (não deu para conferir).

### 2. Arquivos alterados

- `app/campaign.hpp/.cpp` (biblioteca `ib_campaign`): o registro da campanha, a ligação das sessões e os vereditos. Não
  usa nada do Windows.
- `app/campaign_window.hpp/.cpp`: a janela, as travas de arquivo e a conferência sem janela.
- `app/illbleed_main.cpp`: as opções; a gravação chega ao disco antes do save; F5 marca um problema na gravação.
- `system/machine/session_run.*`: aviso de progresso, que também permite parar. `runtime/src/session.cpp`: os erros
  dizem só o nome do arquivo.
- `tests/unit/campaign.cpp` (`campaign_record`) e modo `campaign` de `tests/integration/ib16_session.cpp`
  (`ib16_campaign_check`).

### 3. Evidências e decisões

- **Cada sessão continua do último save provado.** O começo de uma sessão tem de ser um cartão e uma configuração que a
  gravação anterior mostra. Se o arquivo do fim se perder numa queda, vale o último save que a gravação confirma.
- **Fechar sem salvar não quebra nada.** A sessão fica na campanha e a próxima começa do mesmo ponto. A janela avisa.
- **Selo.** Quando a sessão fecha, cada arquivo dela ganha uma soma SHA-256 no registro `campanha.txt`, que só cresce.
  O selo acha dano e troca de arquivo. Quem refizer o selo ainda precisa passar pela reprodução.
- **Queda do jogo, da janela ou do PC.** Ao reabrir, a sessão pendente é fechada e conferida. Uma última linha pela
  metade no registro é descartada.
- **A conferência não atrapalha.** Ela roda com prioridade baixa e em até três sessões ao mesmo tempo. O jogador pode
  jogar de novo antes de ela acabar.
- **Nenhuma campanha é aprovada ainda.** O máximo é "todas as sessões são iguais", porque o fim do jogo só passa a ser
  detectado na IB16.2.
- **Aparência.** A primeira versão ficava borrada em tela com escala de 200% e com botões antigos. Agora a janela usa a
  resolução da tela e os controles atuais do Windows.
- A ideia de campanha com sessões e cartão próprio vem do Blue Stinger (MIT). O código é novo.

### 4. Comandos e resultados

```
campaign_record                        -> ok, 4 s (registro, selo, ligação das sessões, quedas, arquivos perdidos)
ib16_campaign_check (3 sessões, 1740 campos, jogo de verdade) -> ok, 12 s
  fechada com save, interrompida depois de outro save, continuada desse save -> as três iguais
  outro conteúdo no save da sessão 2   -> só ela é acusada, no campo 360, o esperado
janela, com o jogo instalado (Visual Studio e compilador portátil)
  jogar 24 s e fechar                  -> conferida sozinha: igual, em 7 s
  matar o jogo                         -> interrompida; igual até o último segundo gravado
  jogar de novo antes de a conferência acabar -> as duas conferidas depois
  matar o jogo e a janela, e reabrir   -> sessão recuperada e conferida
  parar e fechar durante a conferência -> fecha em 0,2 s, sem processo sobrando
campanha de um compilador conferida pelo programa do outro -> igual, em 6 s (65 s de jogo)
estragos em cópias da campanha (--verificar-campanha)
  nenhum                               -> 0
  um byte da gravação trocado          -> 1, arquivo alterado e diferença no campo 897
  arquivo apagado                      -> 1, diz qual falta
  fim da gravação cortado              -> 1, arquivo alterado e a sessão seguinte sem ligação
  fim cortado com o selo refeito       -> 1, a sessão seguinte sem ligação
  outro começo com o selo refeito      -> 1, os saves não são os desta gravação
  sessão tirada do registro, registro estranho, campanha aberta em outra janela -> 2, com o motivo
  última linha do registro pela metade -> 0, volta ao que valia antes dela
```

### 5. Comparação com a referência

O Blue Stinger usa um programa em Python fora do jogo. Aqui o monitor é o próprio `Illbleed.exe`: nada a instalar. A
conferência repete uma sessão cerca de três vezes mais rápido que ao vivo.

### 6. Riscos e limitações

- **No jogo instalado, nenhuma sessão teve save.** O caso com save usa uma escrita simulada no cartão, no teste. O save
  feito pelo jogo é da IB16.3.
- Todas as sessões têm segundos. Horas de jogo são da IB16.3.
- Quem mudar a gravação, os saves e o selo juntos, de modo coerente, faz outra campanha válida. O monitor protege contra
  dano e engano, não contra fraude.
- Falta de luz foi imitada matando os processos e cortando o arquivo, não desligando o PC.
- A janela é do Windows. O núcleo é portátil; a janela do Linux é da IB18.

### 7. Dados privados não versionados

As campanhas e a instalação de teste (`tmp/rel161/`). As campanhas do jogador ficam em
`%LOCALAPPDATA%\IllbleedRecomp\campanhas`, com os saves de cada sessão. Os saves normais não são lidos nem alterados.

### 8. Critérios de saída

- [x] Queda, arquivo alterado, sessão sem save, cadeia quebrada e fim cortado, com o jogo de verdade.
- [x] A janela funciona nos dois compiladores.

### 9. Próximos passos

IB16.2: o que cada sessão visitou, o fim do jogo e os créditos por dois sinais, e rever uma gravação com imagem e som.

## IB16.2: cobertura, fim do jogo e rever uma gravação

### 1. Objetivo e escopo

Saber o que a campanha visitou e se ela chegou ao fim, e poder ver de novo uma sessão gravada.

- A conferência anota, por sessão, os arquivos do disco lidos, as cenas, as funções do jogo que rodaram e os serviços
  usados. `cobertura.txt`, na pasta da campanha, lista o que foi visto e o que nunca foi.
- O fim do jogo só conta com dois sinais independentes na mesma sessão. Com ele e todas as sessões iguais, a campanha
  recebe "APROVADA".
- `Illbleed.exe --assistir PASTA` mostra a sessão com imagem e som. `--a-partir MINUTOS` começa daquele ponto. No monitor
  é o botão "Assistir".

### 2. Arquivos alterados

- `system/machine/coverage.*`: o que foi visto, em texto, e a soma de várias sessões. `coverage_recorder.cpp`: quem
  observa a máquina.
- `system/machine/session_run.*`: a reprodução passo a passo (`SessionReplay`), usada pela conferência e pela janela.
  `hybrid_machine.*` e `boot_bus.*`: marcas de bloco e de serviço usados.
- `app/coverage_report.*`: o arquivo de cobertura de cada sessão e a lista em português. `app/campaign.*`: a aprovação.
- `app/illbleed_main.cpp`: `--assistir`. `app/campaign_window.cpp`: o botão e a ajuda.
- `tests/unit/coverage.cpp` (`coverage_record`), `tests/unit/campaign.cpp`, `tests/integration/ib16_coverage.cpp`
  (`ib16_coverage_route`, `ib16_ending_A`, `ib16_ending_B`) e `ib16_session.cpp`.

### 3. Evidências e decisões

- **Primeiro sinal, na memória.** Os créditos são a cena 36 de 39. Um byte do jogo vai de 1 a 7 enquanto eles passam, e
  7 é o fim.
- **Segundo sinal, no disco.** Cada final tem a própria música de créditos. O sinal exige 95% dos setores dela lidos. Uma
  leitura solta do arquivo não basta.
- **Os dois finais foram medidos.** Uma marca do jogo escolhe entre eles. No final A foram lidos 1.380 de 1.436 setores
  da música (96,1%); no final B, 1.379 de 1.379. Os créditos levam cerca de 3 min 40 s, e apertar botões não os encurta.
- **Um sinal só não aprova.** O relatório diz qual apareceu. Sinais em sessões diferentes também não contam.
- **A cobertura vale para uma gravação e um programa.** O arquivo guarda as somas dos dois. Se faltar, for cortado ou
  mudar, a sessão é conferida de novo.
- **Observar não muda o jogo.** A conferência com cobertura dá os mesmos resumos campo a campo.
- **Assistir é a mesma conferência com imagem.** A janela compara o jogo o tempo todo e avisa se ficar diferente. Não
  escreve saves, configurações nem arquivos da campanha.

### 4. Comandos e resultados

```
coverage_record                        -> ok (texto, soma, arquivo cortado, busca de funções)
campaign_record                        -> ok; um sinal só, sinais em sessões diferentes e campanha de teste não aprovam;
                                          cobertura ausente, cortada, trocada ou alterada faz conferir de novo
ib16_coverage_route (parque)           -> ok; o observador bate com a máquina: funções, arquivos e cenas
ib16_ending_A / ib16_ending_B          -> ok; os dois sinais aparecem, no final certo (69 a 87 s cada)
ib16_session_replay, ib16_campaign_check -> ok, com a cobertura ligada
custo da cobertura (2.426 campos, três medidas alternadas, tempo de processador)
  sem 14,44 s, com 14,50 s             -> diferença dentro do ruído
jogo instalado, --assistir (Visual Studio, Vulkan)
  sessão de 40 s até o fim             -> igual, em 42,7 s contando a abertura
  a partir de 1 min 30 s, de 1 min 56 s -> 52 s para chegar lá com outros três jogos rodando; igual até o fim
  entrada trocada na gravação          -> para e acusa diferença, código 1
  pasta sem gravação                   -> explica e sai com 2
  pausa, avanço e Esc                  -> funcionam; fechar antes do fim não é erro
  arquivos das gravações e configurações -> idênticos antes e depois
monitor, botão "Assistir"              -> abre a última sessão, ou a marcada na lista
compilador portátil                    -> instala; confere a campanha do outro compilador igual; --assistir igual
```

### 5. Comparação com a referência

O Blue Stinger reconhece o fim por créditos vistos na reprodução. Aqui a ideia é a mesma, com os sinais medidos no disco
do Illbleed. O código é novo.

### 6. Riscos e limitações

- **Nenhuma rota joga o jogo até o fim.** Nos testes, a cena dos créditos foi pedida pela memória, a partir do título. O
  caminho real até ela só será visto na partida (IB16.6).
- Se o jogador fechar o jogo antes de os créditos acabarem, a campanha não é aprovada. A ajuda da janela avisa.
- "Nunca visto" não é defeito. O jogo tem caminhos opcionais e arquivos que uma partida só não usa.
- A lista de funções vem da análise do programa: 5.021 funções. Na rota do parque, 2 de 2.115 funções chamadas não
  estavam nela.
- Os serviços 2, 10, 13, 15 e 19 aparecem como não vistos, porque as funções da SEGA já refeitas em C++ não passam pelo
  contador.
- A janela de assistir é do Windows. A do Linux é da IB18.

### 7. Dados privados não versionados

As gravações e a instalação de teste (`tmp/rel162/`). A cobertura do jogador fica na pasta da campanha dele e contém
nomes de arquivos do disco, sem conteúdo.

### 8. Critérios de saída

- [x] Dois sinais independentes do fim, medidos no disco, para os dois finais.
- [x] Lista do que foi e do que nunca foi visto.
- [x] Rever uma gravação com imagem e som.

### 9. Próximos passos

IB16.3: sessão piloto com jogo novo, save feito pelo próprio jogo, continuar noutro dia, derrubar o jogo e retomar.

## IB16.3: sessão piloto

### 1. Objetivo e escopo

Fazer, sem o mantenedor, uma campanha curta como a dele: jogo novo, save pelo próprio jogo, fechar, continuar noutro dia,
salvar de novo, derrubar o jogo e retomar. Tudo gravado e conferido.

- As três sessões rodam no teste `ib16_pilot` e no jogo instalado, pela janela do monitor.
- Telas que nenhuma gravação abria (mapa, itens, personagem, salvar e carregar) entraram na conta dos acessos a
  aparelhos: uma busca no programa do disco acha os acessos sem precisar executar cada tela.

### 2. Arquivos alterados

- `tools/dev/find_device_sites.py`: a busca. `tests/unit/device_sites.py` (`device_sites`) e os testes
  `us_device_sites_main` e `us_device_sites_boot`, sobre o disco.
- `config/ib15_sites_main_us.tsv` (de 380 para 451 linhas) e `config/ib15_sites_boot_us.tsv` (de 136 para 162).
- `runtime/.../session.*`: um só leitor de rotas de botões (`readRoute`), usado pelos testes e pelo jogo.
- `app/illbleed_main.cpp`, `app/campaign_window.*`: `--rota ARQUIVO`, só para testes. O jogo aperta os botões do arquivo e
  fecha no fim. Só vale com `--gravar`, ou com `--campanha --teste`.
- `config/ib16_route_pilot_{1,2,3}_us.txt`: os botões das três sessões. `tests/integration/ib16_session.cpp`: o modo
  `pilot`; o modo `write` serve para sessões longas.

### 3. Evidências e decisões

- **O save é do jogo.** A rota vai a pé até o estúdio de fotos do parque e responde "sim" à câmera. O jogo grava 36
  blocos no cartão. A resposta "não" vem marcada, então apertar A sem olhar não salva.
- **Carregar volta ao lugar exato.** A sessão 3 não anda até o estúdio: ela aparece onde a sessão 2 salvou.
- **O caso negativo.** Sem o botão que troca "não" por "sim", o jogo não salva, e a conferência acusa a diferença antes do
  campo do save.
- **A busca de acessos.** Ela segue o código a partir de cada função e guarda as constantes que podem estar em cada
  registrador. Três trechos ficaram de fora com motivo escrito: a tela de erro do kit da SEGA, a linha serial de
  desenvolvimento e um falso positivo. As linhas novas têm a marca `(static)`: foram lidas, ainda não vistas rodando.
- **`--rota` não aprova nada.** Uma campanha de teste nunca é aprovada, e sem `--teste` a opção é recusada.

### 4. Comandos e resultados

```
ctest ib16_pilot
  sessão 1: 5427 campos, 1 save de 36 blocos
  sessão 2: 5424 campos, continua do save, salva de novo e é cortada
  sessão 3: 3262 campos, aparece onde a sessão 2 salvou
  3 min 55 s de jogo                   -> as três reproduzidas iguais; "teste reproduzido"
  sem o botão que troca "não" por "sim" -> outro jogo, acusado no campo 3865
sessão longa, uma hora de jogo         -> 216250 campos, 216000 leituras do controle, 3179 entradas, 1 save,
                                          arquivo de 1,9 MB; o jogo instalado a reproduziu igual em 19 min
jogo instalado, pela janela do monitor
  sessão 1: joga, salva, fecha sozinha -> conferida igual
  sessão 2: continua, salva; o jogo e a janela são derrubados 4 s depois
  janela aberta de novo                -> recupera a sessão 2 sozinha e a confere igual
  sessão 3: continua do save           -> 3 min 35 s em 3 sessões, "teste reproduzido"
  saves normais do jogador             -> mesmos bytes e mesma data antes e depois
```

### 5. Comparação com a referência

O Blue Stinger fez a sessão piloto à mão, com o jogo aberto. Aqui ela é uma rota fixa, que virou teste. O código é novo.

### 6. Riscos e limitações

- A rota fica no parque. Fases, combates e chefes não foram jogados nem gravados.
- A busca não acha um endereço que o jogo calcula a partir de dados. O jogo atende e registra um acesso assim, e a IB16.7
  cobra a lista vazia.
- "Noutro dia" é o relógio do teste um dia à frente. No jogo instalado, as três sessões foram seguidas.
- A sessão de uma hora usa a rota do piloto e depois botões e direções sorteados com semente fixa. Ela prova duração, não
  avanço no jogo.

### 7. Dados privados não versionados

A instalação, os saves e as gravações de teste (`tmp/rel163/`). As rotas versionadas têm só botões e contagens.

### 8. Critérios de saída

- [x] Verificação aprovada de ponta a ponta. Por ser teste, o resultado é "teste reproduzido".
- [x] Saves normais do jogador intactos.

### 9. Próximos passos

IB16.4: guia curto em português, com onde salvar e como terminar.

## IB16.4: guia curto da partida

### 1. Objetivo e escopo

Um guia de uma página, em português, para o mantenedor jogar a campanha gravada sem precisar perguntar nada: começar,
salvar, parar, continuar, o que fazer se algo der errado e como terminar.

- O guia e um atalho vão para a pasta do jogo instalado.
- O texto de ajuda da janela da campanha diz o mesmo e aponta para o guia.

### 2. Arquivos alterados

- `tools/dist/GUIA-DA-PARTIDA.txt`: o guia. `tools/dist/Jogar-e-Gravar-Campanha.cmd`: abre a janela da campanha.
- `builder/builder_core.cpp`: copia os dois para a instalação. O `LEIA-ME.txt` os cita.
- `app/campaign_window.cpp`: a ajuda fala da câmera de fotos, do "No" já marcado e do LOAD GAME.
- `tests/unit/campaign_guide.py` (`campaign_guide`): cada nome entre aspas no guia tem de existir no programa.

### 3. Evidências e decisões

- **Onde salvar.** O jogo só salva em câmeras de fotos. A primeira, no estúdio do parque, foi usada na sessão piloto da
  IB16.3. As respostas "No" já marcadas também foram vistas nela.
- **Terminar são os créditos.** Eles duram cerca de 4 minutos e são o sinal do fim medido na IB16.2. Fechar antes deixa a
  campanha sem aprovação, por isso o guia dá a isso uma seção.
- **O caso negativo do teste.** Com um botão da janela renomeado, o teste acusa que o guia cita um nome que não existe.

### 4. Comandos e resultados

```text
guia.py: jogo instalado pelo Builder, passos do guia na ordem                         -> 0 (354 s)
  LEIA-ME cita o guia; o atalho "Gravar a partida" abre a janela com os 7 botões
  gravação de verdade fechada sem save -> aviso "a última sessão não teve save", conferência "REPRODUZIDA, MAS INCOMPLETA"
  sessão de teste 1 até o save do jogo -> 1 min 30 s, "TESTE REPRODUZIDO: todas as sessões são iguais"
  sessão 2: save, jogo e janela derrubados -> 2 min 41 s em 2 sessões, igual
  sessão 3: continua do save            -> 3 min 35 s em 3 sessões, igual
  saves normais do jogador              -> não foram tocados
ctest -R "campaign_guide|builder_install"                                             -> 2/2 (50 s)
```

Na primeira tentativa o PC estava a 100% com outros programas: uma sessão de 91 s levou 4 min e meio e passou do limite do
roteiro. Só o limite de espera do roteiro mudou.

### 5. Comparação com a referência

O Blue Stinger tem um guia da partida. Aqui o texto é novo e segue as telas e os saves do Illbleed.

### 6. Riscos e limitações

- A pergunta "Would you like to take a photo?" está nos textos do jogo, mas não foi vista em jogo. O guia a cita como
  possível.
- O guia não lista as câmeras das fases, porque nenhuma rota passou por elas.
- Os passos foram seguidos com a rota do piloto no lugar das mãos. Nenhuma pessoa de fora leu o guia ainda.
- O guia muda junto com o menu quando houver escolha de idioma (IB17-L) e será conferido de novo no pacote da IB16.5.

### 7. Dados privados não versionados

A instalação e as gravações de teste (`tmp/rel163/`).

### 8. Critérios de saída

- [x] Guia seguido passo a passo no jogo instalado pelo Builder.

### 9. Próximos passos

IB17: edições Original e Remastered. O pacote da partida (IB16.5) fecha depois de IB17 a IB19.

## Correções durante a IB16: resolução interna e transparências nas fases

### 1. Objetivo e escopo

Dois defeitos de desenho que o jogador vê:

- **Resolução interna.** Em 2x, 3x ou 4x, a janela recebia a imagem comum de 640x480 na parte jogável. A opção gastava placa
  de vídeo e não mudava nada na tela.
- **Transparências.** Nas fases, manchas e sombras do chão cobriam a barra de vida e outros objetos transparentes mais
  próximos.

### 2. Arquivos alterados

- `system/bus/boot_bus.*`: guarda uma imagem grande por área da memória de vídeo, em vez de só a última.
- `system/pvr/pvr_render.cpp`: a ordem das faixas transparentes usa só a parte que aparece na imagem.
- `system/machine/hybrid_machine.cpp`: a imagem grande mostra as mesmas linhas que o console.
- `tests/integration/ib16_high_picture.cpp` (`ib16_high_picture`).
- `tests/integration/us_input_route.cpp`: a rota em 2x compara a imagem que chega à janela.
- `tests/unit/legacy_devices.cpp`: ordem das transparências.
- `tests/integration/us_perf_route.cpp`: opções `--scale` e `--window`, para medir como na janela do jogo.

### 3. Evidências e decisões

- **Resolução: causa.** O jogo mostra uma área da memória de vídeo enquanto desenha na outra. O programa guardava só a última
  imagem grande, que é sempre a da área que ainda não está na tela.
- **Resolução: o que desfaz uma imagem guardada.** Uma escrita do processador ou outro desenho na mesma área, como antes. Uma
  leitura não desfaz mais.
- **Resolução: como apareceu.** O teste da imagem larga (IB17.3) contou o que a janela recebe. O teste antigo de 2x
  (`us_input_route_scale2`) aceitava a imagem comum. Agora ele exige a imagem grande e a compara, reduzida, com as
  referências.
- **Resolução: linhas.** O console mostra 478 das 480 linhas da imagem. A imagem grande mostrava as 480; agora mostra as
  mesmas 478, e mudar a resolução não desloca a imagem.
- **Transparências: causa.** O console ordena as transparências ponto a ponto. O programa ordena por faixa, pelo canto mais
  próximo da câmera. Um pedaço de chão que passa por trás da câmera tem um canto muito próximo, a milhares de pontos fora da
  imagem, e ia para a frente da barra de vida.
- **Transparências: correção.** Cada triângulo é cortado nas bordas da imagem antes de se olhar a distância. A ordem vale para
  o desenho por software e por Vulkan, porque os dois usam a mesma lista.
- **Transparências: como apareceu.** O início de cada uma das seis fases foi aberto por uma ferramenta de desenvolvimento, que
  troca o lugar de partida de um jogo novo. Nenhuma rota anterior passava pelas fases.

### 4. Comandos e resultados

```text
ib16_high_picture, com uma só imagem guardada (como antes) -> 0 imagens grandes e 2972 comuns, falha
ib16_high_picture, com a correção                          -> 2841 grandes e 131 comuns; 0 diferentes; mesmo jogo em 3089 campos
ib_legacy_devices_tests, com a ordem antiga                -> 2 falhas (chão na frente da barra; faixa fora da imagem)
ib_legacy_devices_tests, com a correção                    -> ok
```

O primeiro teste também confere que cada imagem grande é a do mesmo quadro que o console mostra. Em 16 imagens de quatro
fases, com a mesma rota e as duas ordens, 10 mudaram. A barra de vida coberta na fase HS ficou inteira.

**As referências da IB15 foram regravadas.** Das 40 linhas, só uma mudou (campo 1500), e nela só a imagem: 4 pontos, com
diferença máxima de 8 em 255. Memória, som, vozes, interrupções e disco são iguais. A mudança vem da ordem nova das
transparências.

Pontos em que uma transparência mais longe ficou por cima de uma mais perto, contados nas listas de desenho das fases:

| Imagem | Ordem antiga | Ordem nova |
|---|---|---|
| Fase HS, primeira | 51183 | 38176 |
| Fase HS, segunda | 3274 | 917 |
| Quarta da tabela (HK), primeira | 23374 | 1508 |
| Quarta da tabela (HK), segunda | 11389 | 1177 |
| Sexta da tabela (HT), primeira | 48561 | 6842 |
| Sexta da tabela (HT), segunda | 10542 | 906 |

Em nenhuma imagem medida a ordem nova foi pior.

### 5. Comparação com a referência

Não há imagem de um Dreamcast real para as fases. A conclusão vem da lista de desenho do próprio jogo: a barra está a 0,90 e o
chão que a cobria, a 0,025, em uma escala em que o maior fica na frente.

### 6. Riscos e limitações

- Com a imagem grande chegando de verdade à janela, a cópia dela passa a custar tempo. A medida de 1x a 4x está no PR.
- A memória cresce em até duas imagens: cerca de 40 MB em 4x.
- Não foi conferido em que versão a resolução interna deixou de funcionar.
- A ordem continua por faixa. Duas transparências que se cruzam dentro da imagem ainda podem sair diferentes do console.
  A ordem ponto a ponto, como no console, fica para a IB17.4.

### 7. Dados privados não versionados

As imagens das fases (`tmp/rel170/`).

### 8. Critérios de saída

- [x] A janela recebe a imagem grande nos campos da parte 3D.
- [x] A barra de vida fica na frente do chão nas fases vistas.

### 9. Próximos passos

IB17: edições Original e Remastered.
