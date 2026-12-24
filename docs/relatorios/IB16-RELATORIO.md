# IB16: campanha completa gravada

**Situação: em andamento.** A etapa sai em PRs pequenos, um por subetapa do
[plano até a partida](../planos/PLANO-ATE-A-PARTIDA.md).

| Subetapa | Situação |
|---|---|
| IB16.0 Gravar e reproduzir uma sessão | feita (24/12/2026) |
| IB16.1 Monitor de campanha | pendente |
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
- A reprodução não toca som nem mostra a imagem. Ver a sessão é da IB16.1.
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
