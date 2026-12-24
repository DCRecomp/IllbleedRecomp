# IB16: campanha completa gravada

**Situação: em andamento.** A etapa sai em PRs pequenos, um por subetapa do
[plano até a partida](../planos/PLANO-ATE-A-PARTIDA.md).

| Subetapa | Situação |
|---|---|
| IB16.0 Gravar e reproduzir uma sessão | feita (24/12/2026) |
| IB16.1 Monitor de campanha | feita (24/12/2026) |
| IB16.2 Cobertura e fim do jogo | pendente |
| IB16.3 Sessão piloto | pendente |
| IB16.4 Guia curto | pendente |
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
