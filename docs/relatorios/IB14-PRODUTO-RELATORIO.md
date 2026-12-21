# IB14 (produto) — desempenho, Vulkan, Recomp Store, tela do Recompiler e menu do jogo

**Data: 30/11/2026.** O usuário testou uma versão compilada e relatou quatro problemas:
- o jogo travava e não parecia usar o Vulkan;
- o `recomplauncher.json` pedia opções que o `ib-builder` não tinha;
- o Recompiler não tinha uma tela própria;
- o jogo não tinha menu de configurações.

Os quatro foram resolvidos, na ordem que o usuário escolheu.

## 1. Desempenho e Vulkan

Medição no roteiro da IB06 (2118 campos), contando o tempo de host por campo:

| Configuração | Média | Campos acima de 16,7 ms | Pior 5% | Pior |
|---|---|---|---|---|
| Antes, render por software (jogo instalado com `--software`) | 12,7 ms | 733 | 23,0 ms | 33,6 ms |
| Antes, Vulkan (o padrão do jogo instalado) | 22,1 ms | 1061 | 49,4 ms | 61,0 ms |
| Agora, software | 10,3 ms | 100 | 16,6 ms | 19,7 ms |
| **Agora, Vulkan (padrão)** | **8,6 ms** | **24** | **13,3 ms** | 30,2 ms |

O que mudou:
- **Render em paralelo** (`BootBus::asyncRender`, `pvr::renderPixels`/`writeFrame`):
  - o quadro é desenhado em outra linha de execução, a partir de uma cópia da VRAM e dos registradores;
  - ele é gravado na VRAM no próximo ponto em que o resultado pode ser observado: o próximo render, um acesso do processador à área do quadro, ou `finishRender`.
- **Exibição sem espera** (`BootBus::onDisplay`):
  - um campo que começa com um render em andamento é exibido quando o render termina, com no máximo um campo de atraso;
  - antes, o processador esperava o render no início de cada campo, o que somava 4 s no roteiro.
- **Cache de texturas**:
  - a decodificação fica guardada pelo conteúdo da textura: os bytes de origem, o formato e a paleta;
  - no Vulkan, as imagens já enviadas, os buffers e o pool de descritores também são reaproveitados;
  - a lista de comandos caiu de 9,6 para 0,9 ms, e o Vulkan de 12,5 para 4,7 ms por quadro.
- **Janela pelo Vulkan** (`native/vulkan_present.*`):
  - o Vulkan cuida da swapchain, da escala na GPU, do 4:3 com bordas pretas e da apresentação *mailbox*, ou FIFO com VSync;
  - o GDI continua como recuo;
  - conferido: a imagem aparece e a janela redimensionada mantém o 4:3.
- **Contas de tempo**: o `tick()` por bloco deixou de usar divisões de 64 bits. O resultado não mudou; o efeito no tempo foi pequeno.
- **Crash corrigido**: o objeto do Vulkan era destruído antes de um render pendente terminar. Agora ele é declarado antes da máquina.

As capturas do roteiro, comparadas com o Flycast, ficaram iguais às de antes (28,6 / 25,5 / 25,6 / 30,5 dB). Isso vale também no novo teste `us_input_route_game_config`, que roda com Vulkan, render em paralelo e exibição sem espera.

## 2. Recomp Store

- `ib-builder` ganhou estas opções:
  - `--progresso-launcher` (`progress <0..1> <passo>`, com o avanço da compilação pelas linhas `[n/m]` do Ninja);
  - `--saves-portatil` e `--saves-documentos` (com `--documentos` como apelido);
  - `--compilador-portatil`.
- **Compilador portátil** (`builder/portable_compiler.*`):
  - baixa Zig 0.13.0, CMake 3.30.5 e Ninja 1.12.1 oficiais, conferidos pelo SHA-256;
  - extrai com o `tar` do Windows e monta o toolchain do CMake em `%LOCALAPPDATA%\IllbleedRecomp\compilador`.
  - Conferido de ponta a ponta: o Zig/Clang compilou o jogo inteiro, que passou na verificação de imagem e som e carrega o Vulkan.
  - Na mesma verificação, o build do Zig levou 11,9 s e o do MSVC 13,3 s.
  - Para isso, o arquivo `VERSION` virou `VERSION.txt`. Num disco que não diferencia maiúsculas, ele ocupava o lugar do `<version>` da biblioteca padrão do Clang.
- **Vulkan sem o Vulkan SDK**:
  - headers da Khronos em `third_party/vulkan` (Apache-2.0 ou MIT);
  - `vulkan-1.dll` carregado em tempo de execução (`native/vk_loader.*`);
  - SPIR-V guardado em `native/shaders/spirv`. O teste `spirv_current` confere que ele bate com os fontes GLSL quando há `glslc`.
  - O Builder sempre liga o Vulkan. O jogo recua para software e GDI quando a máquina não tem driver Vulkan.
- **Saves e configurações**:
  - `instalacao.toml` diz onde ficam os saves;
  - `configuracoes.toml` guarda vídeo, render e som;
  - a reinstalação preserva `save\`, `controles.txt` e `configuracoes.toml`.
- **Manifesto** (`tools/dist/recomplauncher.json`):
  - entrada `game` (.gdi ou .chd) e `prepare` com `--saves-portatil --progresso-launcher`;
  - opção do compilador portátil;
  - saves, pastas, ações e códigos de saída;
  - configurações de vídeo e som ligadas ao `configuracoes.toml`.
  - Conferido contra o esquema oficial do SDK: 0 erros, e um manifesto errado de propósito foi recusado.

## 3. Tela do Recompiler (`builder/main_gui.cpp`)

- **Campos**: idioma (pt-BR/en-US, com troca na hora), imagem do disco, pasta de instalação, modo portátil (com o lugar dos saves) e compilador portátil (marcado quando não há Visual Studio).
- **Botões**: Recompilar, Cancelar, Abrir pasta, Jogar e Ajuda (F1).
- **Progresso**: pelo nome traduzido da etapa.
- **Erros**: mensagem simples por etapa (disco, compilador, compilação, teste, instalação, `chdman` ausente), com o detalhe e o caminho do `builder.log`.
- **Cancelar**: encerra a ferramenta em execução e tudo o que ela abriu (um *job* do Windows). A instalação anterior não muda.
- **Conferido na tela**: português e inglês, erro de `chdman` ausente, e cancelamento durante a recompilação (log com `cancelled`, nenhum processo restante).

## 4. Menu no jogo (`app/settings_menu.*`)

- **Abertura**: Esc, F1 ou o botão Back do controle. O jogo fica pausado enquanto o menu está aberto.
- **Vídeo**: modo de tela (janela, tela cheia, sem bordas), VSync, imagem suave ou nítida, e renderizador (vale ao reiniciar).
- **Som**: volume de 0 a 100 e mudo.
- **Controles**: troca de qualquer ação por uma tecla ou um entrada do controle, e "Restaurar padrões".
- **Saída**: "Sair do jogo".
- **Atalho**: Alt+Enter alterna a tela cheia.
- **Conferido no jogo**: abrir o menu, mudar e gravar o VSync, trocar o Start pela tecla P e voltar ao padrão, e sair pelo menu.

## Pacote 0.14.1

Numeração (pedido do usuário em 30/11): `0.<etapa>.<correção>`. A primeira versão desta etapa vira 0.14.0, e esta,
com as correções, vira 0.14.1. O `VERSION.txt` é a fonte do número, e o `Illbleed.exe --version` o mostra.

`dist/Illbleed-Builder-v0.14.1-Windows-x64.zip` segue `docs/padrao/02-PUBLICACAO-RECOMPSTORE.md` da organização.
No topo ficam `Illbleed-Recompiler.exe`, `ib-builder.exe`, `ib-recomp.exe`, `chdman.exe`, `kit\`, `licencas\`,
`LEIA-ME.txt`, `VERSAO.txt` e `recomplauncher.json`. O pacote não leva dados do jogo nem arquivos de
configuração do jogador.

Diferenças em relação ao padrão:
- O esquema oficial atual recusa `prepare.timeout` e `prepare.version`, e os dois saíram do manifesto. O
  Blue Stinger registrou a mesma mudança em 24/11.
- A entrada aceita só GDI e CHD, que são os formatos que o `ib-builder` lê.
- Não há `Illbleed-Developer.exe`.
- O arquivo de versão se chama `VERSION.txt`: um arquivo `VERSION` ocupa o lugar do `<version>` do Clang.

Um erro de atualização apareceu na instalação a partir do zip extraído: o cache do CMake guardava a pasta do kit
anterior. Agora o Builder recomeça o cache quando muda o kit ou o compilador.

## 0.14.3 — áudio acelerado e resolução interna (30/11/2026)

**Áudio mais rápido que o normal.** O usuário relatou o problema. Um log no jogo (`logs\illbleed.log`, uma
linha a cada 5 s) mostrou a causa:
- depois do Start, o jogo rodava a **120 campos por segundo**, o dobro do certo;
- a saída de som descartava metade do áudio.

A exibição sem espera entrega às vezes a imagem de dois campos de uma vez, a partir do momento em que o jogo
desenha a 30 quadros por segundo. Como o laço contava imagens exibidas, executava dois campos no tempo de um.

Correção: o laço passou a contar campos emulados e a marcar o tempo pelas amostras que o AICA produziu. Depois
dela:
- 60,0 campos e 44.100 amostras por segundo;
- 0 amostras descartadas;
- faltas de áudio só nos segundos do boot.

**Resolução interna (menu Vídeo e Recomp Store):** original, 2x (1280x960), 3x (1920x1440) ou 4x (2560x1920),
só com o Vulkan. Ela vale na hora.
- O Vulkan desenha o quadro maior.
- A imagem grande vai para a janela quando o campo exibe o quadro recém-desenhado.
- Uma cópia reduzida, com filtro, vai para a VRAM, porque o jogo continua lendo dela.
- Uma escrita do processador na área do quadro descarta a imagem grande.

Verificação:
- O teste `us_input_route_scale2` roda o roteiro em 2x contra o Flycast. A primeira captura ficou em 26,8 dB
  (28,6 dB em 1x), porque a redução suaviza as bordas.
- Em 4x, a primeira versão caiu para 15 campos por segundo. A leitura de volta da GPU usava memória sem cache.
  Agora ela usa memória com cache, e uma imagem repetida não é copiada nem enviada de novo à GPU. Com isso, o
  jogo em 4x fica em 60 campos por segundo, sem perda de áudio.

## 0.14.4 — imagem e som travando (21/12/2026)

**Problema.** Três jogadores relataram imagem e som travando na 0.14.3, com processadores mais antigos ou mais
lentos que o deste PC.

**Causa.** A emulação não terminava cada campo em 16,7 ms. Nos relatos, campos e amostras de som caem na mesma
proporção, a fila de som esvazia e nenhuma amostra é descartada. O limite é a linha de execução principal do
processador, e não a placa de vídeo. O tempo ia para custos pequenos repetidos milhões de vezes por segundo:
- cada leitura e escrita de memória do código do jogo passava por uma chamada virtual;
- cada conta de ponto flutuante trocava o modo de arredondamento por funções da biblioteca C;
- o código gerado testava, em cada instrução, uma parada que só os testes usam;
- o driver de som, os temporizadores e a consulta de interrupções refaziam trabalho a cada passo;
- a leitura e a cópia do quadro na VRAM iam pixel a pixel, e o disco era lido setor a setor.

**Mudanças.**
- RAM, RAM de som e VRAM são acessadas direto; registradores continuam no caminho completo.
- O arredondamento troca só o registrador de controle da CPU, com a mesma implementação para o código gerado e
  para o executor de referência.
- O teste de parada só existe com `IB_IMAGE_STOP_CHECKS`, usado pelos testes de replay. Sem ele, pedir uma parada
  gera um erro.
- Os dispositivos só são atualizados quando há algo para fazer.
- Os quadros são convertidos por linha, e o disco é lido em grupos de 32 setores.

**Medição.** `ib_us_perf_route` roda o roteiro de entrada (2.100 campos, Vulkan e render em paralelo) sem esperar o
relógio. As duas versões foram geradas com o compilador do jogador e alternadas em três rodadas, num
Ryzen 7 9700X. Tempo por campo, em ms:

| Trecho | 0.14.3 (3 rodadas) | 0.14.4 (3 rodadas) |
|---|---|---|
| Campos 1.500 a 2.000 (parte jogável), média | 11,27 / 15,83 / 15,60 | 5,93 / 5,80 / 4,21 |
| Mesmo trecho, percentil 95 | 15,41 / 18,69 / 22,41 | 6,93 / 6,82 / 6,15 |
| Roteiro inteiro, média | 8,42 / 11,06 / 11,74 | 4,14 / 4,32 / 4,36 |
| Campos acima de 16,7 ms, de 2.100 | 35 / 376 / 290 | 2 / 2 / 3 |

No `Illbleed.exe`, com a abertura rodando por 21 s, o tempo de processador caiu de 12,1 s para 5,4 s.

**Resultado igual.** O estado final da máquina, a VRAM e o som produzido têm o mesmo hash nas duas versões, no
Vulkan com render em paralelo (2.100 campos) e no desenho por software (700 campos).

**Testes.** ctest 57/57. Os testes novos usam valores calculados à mão. Cada um foi conferido com uma cópia do
código com um defeito colocado de propósito (19 defeitos), e todos os defeitos foram detectados.

**Não verificado.**
- Os processadores dos relatos não foram testados. Pela proporção medida aqui, dois dos três ficam com folga, e o
  mais lento fica perto do limite.
- Só o roteiro de entrada foi medido, não as fases mais pesadas do jogo.
- Na primeira execução depois de instalar, os primeiros 10 s tiveram falhas de som (44 faltas). Nas execuções
  seguintes foram 1 ou 2, contra 5 a 11 na 0.14.3.

## Limitações

- Não conferi na tela os modos tela cheia e sem bordas.
- O compilador portátil foi testado neste PC. Ele ainda não foi testado num PC sem Visual Studio.
- A instalação pela Recomp Store não foi testada. O manifesto foi conferido só contra o esquema oficial.
