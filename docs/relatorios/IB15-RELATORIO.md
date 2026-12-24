# IB15: remoção do legado do produto

**Situação: `CONCLUIDA`, com ressalvas.** A etapa saiu em PRs pequenos, um por subetapa do
[plano até a partida](../planos/PLANO-ATE-A-PARTIDA.md). As ressalvas estão na seção 6 de cada subetapa.

| Subetapa | Situação |
|---|---|
| IB15.1 Referências com relógio fixo | feita (24/12/2026) |
| IB15.2 Trechos interpretados viram C++ gerado na instalação | feita (24/12/2026) |
| IB15.3 Produto e validação separados | feita (24/12/2026) |
| IB15.4 Tempo por eventos | feita (24/12/2026) |
| IB15.5 Serviços nativos com nome | feita (24/12/2026) |
| IB15.5b Ritmo do parque | feita (24/12/2026) |
| IB15.6 Fechamento | feita (24/12/2026) |

**Como o jogo está:** o `Illbleed.exe` não tem interpretador de processador (IB15.3) e fala com os aparelhos por serviços
com nome ou funções em C++ (IB15.5). Continuam quatro formatos de dados do console, por decisão do mantenedor de
01/12/2026: listas de desenho, memória de vídeo, registradores das vozes e quadros do controle. Eles ficam para a IB19.

## IB15.1: referências com relógio fixo

### 1. Objetivo e escopo

Ter uma medida exata do jogo antes de tirar qualquer peça. Cada corte seguinte precisa dar o mesmo jogo, ou explicar
a diferença. O escopo é só teste: nenhum arquivo do produto mudou.

### 2. Arquivos alterados

- `tests/integration/ib15_refs.cpp`: a ferramenta, com os modos `capture`, `check` e `repeat`.
- `tests/integration/CMakeLists.txt`: os testes `ib15_references_repeat` e `ib15_references`, e a opção
  `IB_US_IB15_REFS`.
- `docs/planos/PLANO-ATE-A-PARTIDA.md`: a pendência P1 foi resolvida pelo mantenedor.
- `STATUS.md` e este relatório.

### 3. Evidências e decisões

- O jogo inicia pelo disco, com o relógio do console fixo, e segue o roteiro da IB06 por 2400 campos.
- A cada 60 campos, a ferramenta grava uma linha com: imagem exibida, RAM principal, som acumulado, vozes, ordem das
  interrupções e setores lidos. São 40 linhas.
- A ordem das interrupções não inclui o ciclo exato. O ciclo é uma estimativa que a IB15.5b pode mudar.
- O arquivo de referência vem dos dados do disco. Ele fica fora do repositório e é informado por `IB_US_IB15_REFS`.
- `repeat` não precisa do arquivo: duas partidas têm de ser iguais. Caso negativo: com os comandos do roteiro uma
  leitura do controle mais tarde, a diferença tem de ser detectada, e só a partir do primeiro comando.

### 4. Comandos e resultados

```
ib15_refs capture config/ib06_route_us.txt <gdi> <flash> 2400 60 <arquivo>  -> 40 linhas em 42 s
ctest -j 5 -E "<GPU>|builder_install"   -> 54 de 54
ctest -R builder_install                -> 1 de 1
ctest -R "<GPU>"                        -> 6 de 6
```

Total: 61 testes em Release (MSVC), com os dados privados configurados.

### 5. Comparação com a referência

As 40 linhas são iguais, em todos os campos, às que o trabalho local do mantenedor tinha capturado antes das versões
0.14.4 a 0.14.6. As correções dessas versões não mudaram o jogo neste roteiro.

### 6. Riscos e limitações

- O roteiro cobre o início do jogo e cerca de 40 segundos. Ele não prova o resto da campanha.
- A memória de vídeo não entra na linha, só a imagem exibida. A IB15.2 compara a memória de vídeo em teste próprio.
- A captura usa o desenho por software. O Vulkan tem os testes próprios.
- A revisão automática pelo Codex não está disponível nesta conta. A revisão foi própria.

### 7. Dados privados não versionados

O arquivo de referência, o GDI, a flash e o C++ gerado ficam em `tmp/`, ignorado pelo Git.

### 8. Critérios de saída

- [x] Duas capturas iguais (`ib15_references_repeat` e `ib15_references`).
- [x] Teste no CTest, com caso negativo.
- [x] Suíte completa sem falha.

### 9. Próximos passos

IB15.2: o início do disco (IP.BIN), as duas rotinas copiadas para a RAM e o driver de som passam a ser C++ gerado na
instalação. A mesma referência tem de sair igual, com zero instrução interpretada.

## IB15.2: tudo o que o jogo executa é C++ gerado na instalação

### 1. Objetivo e escopo

Três trechos ainda eram interpretados. Agora são gerados e compilados pelo Builder, como o resto do jogo:

| Trecho | Antes, no roteiro de 2400 campos | Agora |
|---|---|---|
| Início do disco (IP.BIN) | 26.272.626 instruções SH-4 interpretadas | 0 |
| Duas rotinas que o jogo copia para a RAM (`0x8c00f400` e `0x8c00fa00`) | 235.773 instruções SH-4 interpretadas | 0 |
| Driver de som `AMAZON/MANATEE.DRV` | 378.470.256 instruções ARM7 interpretadas | 0 |

Fica fora: mover o código para `system/` e tirar os interpretadores do executável (IB15.3).

### 2. Arquivos alterados

- `translator/sh4/src/recomp.cpp` e `image.hpp`: opções `--namespace` (IP.BIN) e `--arm7` (driver de som); a imagem
  gerada leva também as palavras originais, para conferência.
- `legacy/aica/arm7.*`, `aica.hpp` e `sound_driver.hpp`: as contas das instruções ARM7 passaram para o header, sem
  mudança. O driver compilado e o interpretador usam as mesmas contas.
- `legacy/boot/hybrid_machine.*`: roda o IP.BIN, as rotinas copiadas e o driver compilados.
- `CMakeLists.txt`: bibliotecas `ib_boot_image` e `ib_sound_driver`. Sem elas, a configuração para com erro.
- `app/illbleed_main.cpp`: o jogo usa os três. `--verify` falha se algo for interpretado. Se acontecer com o jogador, a
  primeira vez entra no relatório do F5.
- `builder/builder_core.cpp` e `tools/recompile_us.py`: conferem os SHA-256 do IP.BIN e do driver e geram os dois.
- Testes: `ib15_compiled_code.cpp`, `compiled_inputs.hpp`, `ib15_refs.cpp`, `us_disc_entry.cpp`, `us_audio_route.cpp`,
  `us_input_route.cpp` e o `CMakeLists.txt` deles.

### 3. Evidências e decisões

- O código veio do trabalho local do mantenedor, com autorização dele, e foi conferido de novo sobre a versão atual.
- **IP.BIN:** antes de usar, a máquina compara os 32 KB na RAM com o que foi traduzido. Ele só vale até a entrada do jogo.
- **Rotinas copiadas:** a cada entrada, os bytes na RAM são comparados com os do jogo. Se diferirem, o código compilado
  não é usado.
- **Driver de som:** cada instrução confere a palavra na memória de som antes de rodar.
- **Tempo:** o interpretador cobrava 20 ciclos por instrução. O código compilado desses trechos cobra o mesmo, por
  contagem do bloco. Sem isso, o jogo sairia diferente.
- **Atualização:** a identidade do código gerado inclui agora o SHA-256 do tradutor. Uma versão nova gera de novo sozinha.
- O C++ do `1ST_READ.BIN` não mudou: 85 de 85 partes idênticas. Só o `dispatch.cpp` ganhou a tabela de palavras.

### 4. Comandos e resultados

```
recompile_us.py <1ST_READ.BIN> <IP.BIN> <MANATEE.DRV> <ib-recomp> <saida>   -> ok em 2 s; IP.BIN errado e recusado
ctest -E "<GPU>|builder_install"  -> 59/59 em 344 s
ctest -R builder_install          -> 1/1 em 246 s
ctest -R "<GPU>"                  -> 7/7 em 55 s
```

Tempo do mesmo trecho (900 campos, três vezes alternadas, com o PC em uso por outros programas): versão anterior
18,6 a 21,0 s; esta, 13,6 a 15,6 s.

### 5. Comparação com a referência

- `ib15_references_compiled`: as 40 linhas da IB15.1 iguais, com zero instrução interpretada.
- `ib15_compiled_disc`: RAM, memória de vídeo e som iguais aos do caminho anterior, depois de 1300 campos.
- `ib15_compiled_driver`: som, vozes, estado do processador e memória de som iguais. Caso negativo: 115 instruções
  alteradas de propósito são detectadas.
- `us_disc_entry_compiled`: RAM, registradores e PVR sem nenhuma diferença contra a captura do Flycast na entrada do jogo.

### 6. Riscos e limitações

- As duas rotinas copiadas foram encontradas no roteiro do início do jogo. Se outra parte da campanha copiar mais código,
  o interpretador ainda atende e o relatório do F5 registra o endereço. Isso precisa ser verificado antes de ele sair do
  executável (IB15.3).
- Só a edição USA (T46001N V1.002) é aceita, como antes.
- Linux não foi testado (IB18). A revisão pelo Codex não está disponível nesta conta; a revisão foi própria.

### 7. Dados privados não versionados

IP.BIN, driver de som, C++ gerado, referências, GDI e flash ficam em `tmp/` ou na pasta de trabalho do Builder.

### 8. Critérios de saída

- [x] RAM, memória de vídeo e som iguais ao caminho anterior.
- [x] Zero instrução interpretada no roteiro e na conferência da instalação.
- [x] Suíte completa sem falha.

### 9. Próximos passos

IB15.3: serviços do jogo em `system/`, ferramentas de validação em `legacy/`, e um teste que reprova o jogo se um
interpretador voltar.

## IB15.3: o jogo sem interpretadores

### 1. Objetivo e escopo

Separar o que vai para o jogador do que só serve para validar. `system/` tem os serviços do jogo. `legacy/` tem os
interpretadores e o leitor de GDI, usados só pelos testes e pelo Builder (o Builder lê o disco, não interpreta nada).

### 2. Arquivos alterados

- `legacy/{aica,boot,firmware,pvr}` foram para `system/{aica,bus,machine,maple,firmware,pvr}`, sem mudar o comportamento.
- `system/machine/hybrid_compiled_only.cpp` e `system/aica/arm7_compiled_only.cpp`: a resposta do jogo a código não
  compilado é um erro com o endereço.
- `legacy/interpreters/` e `legacy/disc/`: o que saiu do jogo.
- `cmake/check_product_map.cmake` e `CMakeLists.txt`: teste `ib15_product_roles`, com três casos negativos.
- `system/machine/hybrid_machine.hpp`: as quatro rotinas que o jogo copia para a RAM (eram duas).
- `app/illbleed_main.cpp`: sem o leitor de GDI. Includes ajustados no Builder, no tradutor e nos testes.
- `docs/planos/PLANO-ATE-A-PARTIDA.md`: a opção de 60 imagens por segundo existe nas duas edições, com a prova de cada uma.
- `README.md` e `STATUS.md`.

### 3. Evidências e decisões

- **Nenhum outro arquivo do disco tem código SH-4.** Uma varredura dos 2365 arquivos achou 2210 finais de função no
  `1ST_READ.BIN`. O segundo colocado tem 24 em 3,9 MB, compatível com dados.
- **Todo endereço do `1ST_READ.BIN` está compilado:** 554.504 posições traduzidas; as demais não são instruções válidas.
- **A rotina `0x8c0df8a0` copia quatro trechos, não dois.** Além dos já conhecidos, instala os tratadores de exceção
  (`0x8c00f500`) e de falta de TLB (`0x8c00f800`). Nunca rodaram no roteiro, mas agora também são atendidos pelo código
  compilado. O teste confere os quatro na RAM.
- **Erro explícito em vez de interpretar:** é a regra do projeto. O erro mostra o endereço e entra no registro.
- **Instalações anteriores à IB08** (com as faixas do disco na pasta `disc`) precisam instalar de novo. Os saves não mudam.

### 4. Comandos e resultados

```
ctest -E "<GPU>|builder_install"  -> 63 de 63
ctest -R builder_install          -> 1 de 1
ctest -R "<GPU>"                  -> 7 de 7
```

### 5. Comparação com a referência

- `ib15_references` e `ib15_references_compiled`: as 40 linhas iguais.
- `ib15_compiled_disc`: RAM, memória de vídeo e som iguais; `copies_in_ram=4`.
- `ib15_product_roles`: o mapa do `Illbleed.exe` não tem objeto de validação. O mesmo teste reprova um mapa com
  interpretador, um com biblioteca `legacy` e um sem o final próprio do jogo.

### 6. Riscos e limitações

- A varredura do disco não vê código comprimido nem montado na RAM por outra rotina. Só a campanha inteira confirma.
  Se acontecer, o jogo para com o endereço no erro.
- O mapa é conferido no build do MSVC. O compilador portátil do Builder usa as mesmas bibliotecas, sem essa conferência.
- Quando o jogo pede para voltar ao menu do console, ele ainda termina com erro, como antes. Fica para a IB15.5.
- Linux não foi testado (IB18). Revisão própria; o Codex não está disponível nesta conta.

### 7. Dados privados não versionados

Os mesmos da IB15.2, em `tmp/` ou na pasta de trabalho do Builder.

### 8. Critérios de saída

- [x] `Illbleed.exe` sem interpretador, provado pelo mapa do vinculador.
- [x] Três testes negativos.
- [x] Referências iguais e suíte completa sem falha.

### 9. Próximos passos

IB15.4: conferir o tempo por eventos contra as referências.

## IB15.4: tempo por eventos conferido

### 1. Objetivo e escopo

Imagem, som, controle e disco só precisam ser atualizados quando algo vai acontecer. O jogo já faz isso desde a 0.14.4.
Faltava provar, contra uma medida independente, que esse atalho não muda o jogo. O escopo é essa prova.

### 2. Arquivos alterados

- `system/bus/boot_bus.hpp`: `deviceDeadline()`, a hora do próximo evento, para o teste ler e alterar. O jogo não usa.
- `tests/integration/ib15_refs.cpp`: modo `everyblock`.
- `tests/integration/CMakeLists.txt`: teste `ib15_events_every_block`.

### 3. Evidências e decisões

- O mesmo roteiro roda três vezes, por 1200 campos, na configuração do jogo:
  1. com o tempo por eventos, como o jogador usa;
  2. com os aparelhos atualizados depois de cada um dos 177.961.385 blocos, sem atalho nenhum;
  3. com cada evento atrasado em 20.000 ciclos (0,1 ms). É o caso negativo.
- A segunda tem de ser igual à primeira. A terceira tem de ser diferente.
- **O custo de tempo por bloco continua o mesmo.** Trocar essa estimativa muda o jogo e é a IB15.5b.

### 4. Comandos e resultados

```
ctest -R ib15_events_every_block  -> iguais: 20 de 20 linhas; com atraso: 20 de 20 diferentes
ctest -E "<GPU>|builder_install"  -> 64 de 64
ctest -R builder_install          -> 1 de 1
ctest -R "<GPU>"                  -> 7 de 7
```

### 5. Comparação com a referência

As 40 linhas de `ib15_references` e `ib15_references_compiled` continuam iguais.

### 6. Riscos e limitações

- A prova vale para os 1200 campos do roteiro. Outras partes do jogo podem usar aparelhos de outro jeito.
- O teste não diz se o tempo é igual ao do Dreamcast real, que não foi medido.
- Linux não foi testado (IB18). Revisão própria; o Codex não está disponível nesta conta.

### 7. Dados privados não versionados

Os mesmos da IB15.2, em `tmp/`.

### 8. Critérios de saída

- [x] Referências iguais.
- [x] Atualizar os aparelhos a cada bloco dá o mesmo jogo.
- [x] Um evento atrasado é detectado.
- [x] Suíte completa sem falha.

### 9. Próximos passos

IB15.5: as funções do kit da SEGA que falam com os aparelhos passam a ser C++, e os outros acessos passam por serviços
com nome.

## IB15.5: serviços nativos com nome

### 1. Objetivo e escopo

O jogo não deve mais ler nem escrever registradores do console diretamente. Cada acesso vira uma operação de um serviço
com nome, ou uma função em C++ no lugar da função do kit da SEGA.

### 2. Arquivos alterados

- `system/sdk/`: 19 funções do kit em C++ (temporizador, barramento de som, cópias e controles).
- `system/bus/services.*`: os 20 serviços e os endereços de cada um. `boot_bus.*`: as operações e a detecção de acesso
  fora dos serviços.
- `config/ib15_sites_main_us.tsv` e `config/ib15_sites_boot_us.tsv`: as 516 instruções do jogo que usam um serviço. São
  endereços e nomes, sem dado do jogo.
- `translator/sh4/src/{recomp,aot_emit}.*` e `include/sh4/bus.hpp`: opção `--sites`, que gera a chamada do serviço.
- `builder/builder_core.cpp` e `tools/recompile_us.py`: usam as tabelas. Mudar uma tabela gera o código de novo.
- `system/machine/hybrid_machine.*`: troca de funções e lista dos acessos fora dos serviços.
- `system/firmware/boot_firmware.*` e `app/illbleed_main.cpp`: a saída pedida pelo próprio jogo fecha a janela.
- Testes `system_contract`, `recomp_sites` e `ib15_references_disc_sdk`; ferramentas `ib15_probe`, `ib15_fncount`,
  `ib15_fntrace` e `ib15_g2trace`, construídas só quando pedidas.

### 3. Evidências e decisões

- **Como as tabelas foram feitas:** a `ib15_probe` joga o roteiro e anota qual instrução acessa qual aparelho.
- **Mesmo tempo, mesma memória:** cada função em C++ deixa a RAM, a pilha e os registradores como a original e conta os
  mesmos blocos. Uma interrupção no meio dela é atendida no mesmo ponto.
- **Acesso fora dos serviços:** nos testes é erro. No jogo ele é atendido, para não encerrar a partida de quem joga, e a
  primeira vez de cada trecho entra no `illbleed.log` e na gravação do F5, com até 64 trechos. A IB16.7 cobra a lista.
- **Sair pelo jogo:** pedir a volta ao menu do console terminava com erro. Agora fecha a janela e salva como sempre.

### 4. Comandos e resultados

```
ib15_refs check, 2400 campos, com um grupo de funções do kit desligado por vez:
  temporizador, barramento de som, cópias, controles  -> 40 de 40 linhas iguais em cada um
ctest -E "<GPU>|builder_install"  -> 67 de 67
ctest -R builder_install          -> 1 de 1
ctest -R "<GPU>"                  -> 7 de 7
```

### 5. Comparação com a referência

- `ib15_references_compiled` (como o jogador usa): 40 linhas iguais, 5.443.628 chamadas a funções C++, 1.370.618 operações
  de serviço e nenhum acesso fora deles.
- `ib15_references_disc_sdk` (funções do kit como no disco): 40 linhas iguais e nenhum acesso fora dos serviços.
- `system_contract`: acesso direto, serviço errado e leitura da BIOS são recusados; sem o modo de teste, são atendidos e
  contados. `recomp_sites`: tabela inválida ou endereço que não acessa a memória é recusado.

### 6. Riscos e limitações

- **As tabelas cobrem o roteiro, não a campanha inteira.** Um acesso novo aparece no registro. Não é uma queda.
- Os modos de 8 e 16 bits da cópia para o som não passam no roteiro; foram escritos a partir do código original.
- O pedido de saída foi testado na função que o recebe, não dentro do jogo aberto.
- O desempenho não foi medido aqui. A medida é da IB15.6.
- Linux não foi testado (IB18). Revisão própria; o Codex não está disponível nesta conta.

### 7. Dados privados não versionados

Os mesmos da IB15.2, em `tmp/` ou na pasta de trabalho do Builder.

### 8. Critérios de saída

- [x] Referências iguais com e sem cada grupo de troca.
- [x] Acesso fora dos serviços é detectado.
- [x] Suíte completa sem falha.
- [ ] Lista de acessos fora dos serviços vazia na campanha inteira (IB16.7).

### 9. Próximos passos

IB15.5b: o ritmo do parque, que hoje cai abaixo de 60 imagens por segundo nos trechos pesados.

## IB15.5b: ritmo do parque

### 1. Objetivo e escopo

O parque caía para 30 a 58 imagens por segundo nos trechos pesados, em qualquer computador. A causa era o relógio interno:
cada bloco de código do jogo custava 20 ciclos, e o trabalho de um quadro não cabia em 1/60 de segundo.

### 2. Arquivos alterados

- `system/machine/hybrid_machine.*`: 10 ciclos por bloco e a espera do laço de fundo. Os dois valores também são
  entradas da máquina, para os testes compararem com o antigo.
- `tests/integration/ib15_rate.cpp`: mede imagens diferentes por segundo de jogo. Teste novo `ib15_park_rate`.
- `config/ib15_route_park_us.txt`: a rota do parque. São só botões e direções.

### 3. Evidências e decisões

- **Por que 10 ciclos:** nos trechos medidos do parque, um bloco tem de 9 a 11 instruções em média. O processador do
  Dreamcast inicia até duas por ciclo e perde tempo com a memória. Cerca de 1 ciclo por instrução é uma estimativa
  razoável. Com 9 e 11 ciclos o parque também fica em 60, então o valor não está no limite.
- **O laço de fundo:** com blocos mais baratos, o jogo dá mais voltas enquanto espera o próximo quadro, e isso custava 36%
  a mais de tempo na mesma rota. A espera é um laço sem fim em `8c1005f8`, que só roda quando não há mais nada pronto.
  Agora cada volta espera 60 microssegundos de jogo, ou até uma interrupção chamar o jogo de volta.
- **A espera não muda o jogo:** com 3000, 6000, 12000 e 48000 ciclos, cada um dos 50 segundos teve o mesmo número de
  imagens, leituras do controle e setores lidos. Com 24000, um segundo teve uma imagem a menos.
- **Para desfazer:** voltar `kBlockCycles` a 20 e `kIdleCycles` a 0 dá o ritmo anterior.

### 4. Comandos e resultados

```
ib15_rate measure, rota do parque, 50 s de jogo
  custo 20, sem espera -> a partir do segundo 27, 9 segundos abaixo de 60 (o pior com 30)
  custo 10, com espera -> 2 segundos abaixo de 60 (50 e 46), os dois em pausa de carga
  tempo de processador -> 20,8 s antes e 22,8 s agora (média de 2, sem desenhar)
ctest -E "<GPU>|builder_install"  -> 68 de 68
ctest -R builder_install          -> 1 de 1
ctest -R "<GPU>"                  -> 7 de 7
```

### 5. Comparação com a referência

- **Referências novas:** as 40 linhas da IB15.1 foram gravadas de novo, porque o relógio mudou. As três configurações
  (interpretador, produto e funções do kit como no disco) deram arquivos idênticos.
- **A diferença para as antigas:** a abertura carrega mais rápido e o jogo lê o controle pela primeira vez 50 campos antes
  (0,8 s). Do campo 240 ao 2400, essa vantagem fica em exatamente 50. Depois da carga inicial, o jogo não anda nem mais
  rápido nem mais devagar.
- As comparações com o emulador de referência (`us_*`) passam sem mudança nos critérios.
- **Caso negativo:** `ib15_park_rate` roda também com o custo antigo e exige que ele falhe.

### 6. Riscos e limitações

- **Só uma rota do parque foi medida.** Mapa, combates, chefes e outras fases ficam para as rotas da IB16.
- Continua sendo uma estimativa por bloco. O Dreamcast real não foi medido, e não se sabe se ele também caía ali.
- O número é de imagens que o jogo produz por segundo de jogo. A fluidez na tela depende da placa e do computador.
- O jogo usa cerca de 9% a mais de processador nessa rota, em parte porque agora faz os quadros que antes faltavam. A
  medida no programa aberto, com desenho, é da IB15.6.
- Os 30 quadros do título, do menu e das cenas são do próprio jogo e não mudam aqui.
- Linux não foi testado (IB18). Revisão própria; o Codex não está disponível nesta conta.

### 7. Dados privados não versionados

As referências novas (`tmp/rel156/refs.txt`) e os mesmos da IB15.2.

### 8. Critérios de saída

- [x] 60 imagens por segundo na rota do parque, fora das pausas de carga do jogo.
- [x] Mesma duração do jogo depois da carga inicial.
- [x] Referências novas, com a diferença explicada.
- [x] Suíte completa sem falha.

### 9. Próximos passos

IB15.6: regressão completa, instalação pelo Builder, saves da versão anterior, desempenho e o pacote 0.15.0.

## IB15.6: fechamento

### 1. Objetivo e escopo

Conferir o que o jogador recebe: o pacote 0.15.0, a instalação a partir dele, os saves da 0.14.6 e o desempenho no
programa aberto. Nenhum código do jogo mudou nesta subetapa.

### 2. Arquivos alterados

- `VERSION.txt`: 0.15.0.
- `README.md`, `ARCHITECTURE.md`, `STATUS.md` e o plano: o estado atual, sem os "modelos de transição".
- `transitional/`: a pasta só tinha um `.gitkeep` e saiu.

### 3. Evidências e decisões

- **Pacote:** montado a partir do commit, sem arquivos do disco. O jogo foi instalado duas vezes a partir do zip, uma com
  o Visual Studio e outra com o compilador portátil.
- **Saves:** a 0.14.6 instalada criou a `flash.sav`, e a 0.15.0 abriu e regravou o arquivo no mesmo formato. As diferenças
  ficam nos bytes de registro da própria flash, que também mudam entre duas execuções da 0.14.6. O código que grava os
  saves (`native/`) é o mesmo nas duas versões.
- **Cartão de memória:** nenhum save feito pelo jogo existe ainda. Os cartões do teste foram montados por um script no
  formato que a 0.14.6 usa: vazio, com um arquivo e cheio.
- **Um cartão impossível:** a primeira versão do script esqueceu um campo do cartão. Com ele, o próprio jogo pede para
  voltar ao menu do console: a 0.14.6 mostrava um erro e a 0.15.0 fecha sem mensagem. O cartão que o programa cria tem
  esse campo, então um jogador só chega a isso com um arquivo feito por outra ferramenta.

### 4. Comandos e resultados

```
ib-builder a partir do zip 0.15.0   -> ok com MSVC 14.50 e com zig 0.13.0 (532 s, os dois juntos)
jogo instalado, cartão com arquivo  -> 0.14.6 e 0.15.0 (duas compilações): abre, sem aviso, cartão intacto
jogo instalado, cartão danificado   -> as três avisam "CRC mismatch" e não alteram o arquivo
ib_us_save_route, 1500 leituras     -> vazio, com arquivo e cheio: 16 blocos lidos, cartão intacto
ctest -E "<GPU>|builder_install"    -> 68 de 68
ctest -R builder_install            -> 1 de 1
ctest -R "<GPU>"                    -> 7 de 7
```

### 5. Comparação com a referência

Andando no parque, com o jogo instalado, Vulkan em 640x480, cerca de 9,5 s por medida. "Trabalho" é o tempo gasto
em cada quadro; o limite para manter 60 é 16,7 ms.

| Versão | Medidas | Trabalho médio (ms) | 95% dos quadros até (ms) | Quadros acima de 16,7 ms | Faltas de som |
|---|---|---|---|---|---|
| 0.14.6, compilador portátil | 2 | 4,54 e 4,56 | 5,36 e 5,33 | 0 e 0 | 0 e 0 |
| 0.15.0, compilador portátil | 2 | 2,86 e 2,63 | 3,42 e 3,15 | 0 e 0 | 0 e 0 |
| 0.15.0, Visual Studio | 4 | 6,36, 2,79, 2,95 e 2,71 | 8,83, 3,31, 3,51 e 3,27 | 3, 0, 0 e 0 | 1, 0, 0 e 0 |

A 0.15.0 também desenha todos os quadros do trecho (1,00 por campo, contra 0,94 na 0.14.6).

### 6. Riscos e limitações

- **Uma parada não explicada.** Na primeira medida com o Visual Studio, um quadro esperou 0,43 s pelo desenho e o som
  falhou uma vez. As três medidas seguintes, uma delas numa pasta nova, não repetiram. O PC estava dividido com outros
  projetos, mas isso não prova a causa. O monitor da IB16 registra os tempos da campanha.
- **Nenhum save feito pelo próprio jogo foi testado.** A sessão piloto da IB16.3 faz isso.
- Só a rota até o parque foi jogada. A lista de acessos vazia na campanha inteira é da IB16.7.
- As medidas são de um PC só, com RTX 5080. Não valem como mínimo para outros computadores.
- A Recomp Store e um PC sem Visual Studio não foram testados. Linux é da IB18.
- Quatro formatos de dados do console continuam no jogo, por decisão do mantenedor, até a IB19.

### 7. Dados privados não versionados

As instalações (`tmp/rel157*/`), os cartões de teste, os relatórios de desempenho e as referências da IB15.5b.

### 8. Critérios de saída da IB15

- [x] Nenhum interpretador de processador no `Illbleed.exe`, provado pelo mapa do vinculador (IB15.3).
- [x] Aparelhos só por serviços com nome ou funções em C++, no roteiro conferido (IB15.5).
- [x] Modelos antigos só nos testes (IB15.3).
- [x] Regressão completa sem falha, instalação pelo pacote e desempenho sem piora no parque.
- [ ] Confirmação na campanha inteira: IB16.

### 9. Próximos passos

IB16.0: gravar e reproduzir uma sessão. A publicação da 0.15.0 depende do pedido do mantenedor.
