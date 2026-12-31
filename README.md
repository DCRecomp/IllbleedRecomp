# Illbleed Recompiled

O objetivo é entregar o **Illbleed-Recompiler.exe** para Windows. Nele, o jogador seleciona a imagem
do próprio disco de Illbleed. O aplicativo valida a edição, extrai os recursos, traduz o código de
máquina SH-4 para **C++20** e compila esse código localmente para gerar **Illbleed.exe** para Windows x64.
O código do jogo executa nativamente, sem um interpretador SH-4.

> **Estado: pré-lançamento (0.17.0).** O Recompiler gera e instala o `Illbleed.exe` a partir do seu disco. O jogo abre,
> passa pela abertura e chega à área controlável com som, Vulkan e saves. Tudo o que o jogo executa é C++, sem
> interpretador. A campanha inteira ainda não foi conferida do começo ao fim. Baixe o pacote em
> [Releases](../../releases). O projeto segue o mesmo caminho do
> [Blue Stinger Recompiled](https://github.com/DCRecomp/BlueStingerRecomp) e do
> [Head Hunter Recompiled](https://github.com/DCRecomp/HeadHunterRecomp).

*English summary at the end.*

---

## Estado do projeto

| Parte | Situação |
|---|---|
| Identificação do disco, extração e tradução SH-4 → C++20 | concluído (IB01–IB04) |
| Boot e primeiro quadro, conferidos contra o Flycast | concluído (IB05) |
| Roteiro de entrada até a área controlável | concluído (IB06) |
| Arquivos, tempo, controles (SDL3), saves e filmes nativos | concluído (IB07–IB12) |
| Render Vulkan com recuo para software | concluído (IB13) |
| Áudio (64 vozes do AICA, saída SDL3) | concluído (IB14) |
| Recompiler com tela, compilador portátil e Recomp Store | concluído (IB14) |
| Jogo sem interpretador, com serviços nativos no lugar dos registradores do console | concluído; falta confirmar na campanha inteira (IB15) |
| Gravar e reproduzir uma sessão | concluído (IB16.0) |
| Monitor da campanha gravada, com fim do jogo, lista do que foi visto e botão para assistir | concluído (IB16.1 a IB16.4) |
| Edições Original e Remastered no mesmo jogo | em andamento (IB17) |
| Outros idiomas nos textos do jogo | em andamento (IB17-L); o Builder 0.17.0 inclui o pacote PT-BR da L3 |
| Campanha completa, remasterização, Linux | planejado (IB16–IB20) |

Detalhes: `STATUS.md` (estado oficial) e `ROADMAP.md` (plano completo).

## Edições

O instalador pergunta qual edição você quer. O jogo é o mesmo nas duas, e os saves servem nas duas.

- **Original:** começa com a imagem do Dreamcast.
- **Remastered:** começa com a imagem melhorada.

Tudo pode ser ligado ou desligado no menu do jogo, nas duas. Para trocar de edição, instale de novo na mesma pasta: os
saves, as suas configurações, os pacotes de texturas (`mods`), as gravações do F5 (`bugs`) e os `logs` ficam. Um
Recompiler anterior ao 0.15.1 ainda apaga `mods`, `bugs` e `logs`: use o novo.

## Configurações dentro do jogo

Aperte **Esc**, **F1**, **F10** ou o botão **Back** do controle. O jogo pausa e abre um menu com:

- **Vídeo:** tela cheia, janela ou janela sem bordas, tamanho da janela, proporção (4:3, 16:9 com mais cenário
  dos lados, ou esticada), 60 quadros por segundo, VSync, resolução interna de 1x a 4x.
- **Som:** volume e mudo.
- **Controles:** teclas e botões, A/B e X/Y trocados, zona morta do analógico.
- **Idioma do jogo:** inglês ou um pacote de idioma instalado. A troca vale quando o jogo abre de novo. Nenhum
  pacote adicional é necessário para usar o PT-BR incluído no Builder 0.17.0. A tradução foi feita por IA e aguarda
  revisão por falante nativo.
- **Procurar versão nova na internet:** ligado ou desligado (veja abaixo).
- **Sair para a área de trabalho.**

Na Remastered, a tela OPTIONS do próprio jogo também tem a linha **PC SETTINGS**, que abre este menu.

**60 quadros por segundo** vale onde o jogo desenha 30, como o menu principal e várias cenas. Vem ligado na Remastered e
desligado na Original. A velocidade do jogo não muda. Se o PC não acompanha, a opção entra em pausa sozinha.

**Sombra de contato** é uma sombra suave onde os objetos encostam no chão e nas paredes. Vem desligada nas duas edições; o
nível de qualidade Alta liga. Só funciona com Vulkan.

As mudanças valem na hora e ficam salvas; só a troca do renderizador espera o próximo início. **Alt+Enter** alterna a
tela cheia. As opções de vídeo, o som e a zona morta também aparecem no RecompLauncher.

## Qual versão estou jogando?

O menu principal mostra a versão do jogo no canto de baixo, à direita. Se houver uma mais nova, aparece um aviso em
cima, que some quando você escolhe uma opção:

- **"Versão X baixada, mas o jogo ainda é a Y":** o Builder na pasta do jogo já é o novo, mas o jogo foi gerado pelo
  antigo. Gere o jogo de novo pelo Builder ou, no RecompLauncher, com a imagem do disco configurada.
- **"Há uma versão nova":** ao abrir, o jogo lê a lista pública de versões deste repositório no GitHub. Ele não envia nada
  sobre você ou o PC, não baixa e não instala nada. Sem internet, nada aparece. Para desligar: **Esc**, **Procurar versão
  nova na internet**. No RecompLauncher e nas sessões gravadas, o jogo nunca faz essa consulta.

## Problema no jogo? Grave com F5

Aperte **F5** quando o problema aparecer, jogue mais alguns segundos e aperte **F5** de novo. O jogo mostra a pasta
do relatório (`bugs\bug-<número>\`, dentro da pasta do jogo). Envie os arquivos dessa pasta com o seu relato. Os 10
segundos anteriores ao F5 também entram. Nada é enviado pela internet.

**Jogo lento?** Envie também os dois arquivos de texto da pasta `logs`, dentro da pasta do jogo: `illbleed.log` é da
última vez que você jogou e `illbleed-anterior.log`, da vez anterior. Eles dizem a versão, a placa de vídeo, as opções e
quantas imagens o jogo desenhou por segundo. Se a placa de vídeo não puder ser usada, o jogo avisa na tela e diz o motivo.

## Gravar uma sessão inteira

`Illbleed.exe --gravar PASTA` joga e guarda tudo o que você fez no controle. A sessão usa saves próprios, dentro da
pasta; os seus saves normais não mudam. `Illbleed.exe --reproduzir PASTA` joga a sessão de novo sozinho, sem janela, e
diz se o jogo fez a mesma coisa. Nada é enviado pela internet.

`Illbleed.exe --campanha` abre o monitor da campanha gravada: uma janela para jogar em várias sessões, cada uma a partir do
save da anterior, com a conferência feita sozinha.

---

## Para desenvolvedores

```powershell
cmake --preset vs
cmake --build --preset vs-release
ctest --preset vs-release
```

O build de testes gera um executável a partir de um programa SH-4 sintético. Para executá-lo no Windows
após o build acima, use `./build/translator/sh4/Release/ib_sh4_aot_standalone.exe`. O resultado esperado é
`R0=42`.

O modo `ib-sh4-aot --standalone` usa `--entry` para gerar C++20 com um `main`. Para compilar esse C++ em
outro alvo CMake do repositório, vincule `ib_sh4_aot_host`. O ambiente mapeia a entrada como somente leitura,
reserva 64 KiB de RAM para dados e pilha e encerra com um diagnóstico quando a execução depende de um
destino sem código traduzido ou de recursos como interrupções e MMU.

Use `--indirect-target ENDEREÇO_HEX` junto com `--entry` para indicar destinos conhecidos de chamadas
ou saltos indiretos. Repita a opção para incluir vários endereços na mesma imagem.
Para uma tabela de ponteiros absolutos de 32 bits em little-endian, use
`--indirect-table ENDEREÇO_HEX:QUANTIDADE_DECIMAL`. Por exemplo, `--indirect-table 103C:2` inclui os destinos
armazenados em `0x103C` e `0x1040`. O programa continua escolhendo o destino durante a execução.
Para deslocamentos de 16 bits com sinal, use `--indirect-table-rel16 ENDEREÇO_HEX:QUANTIDADE_DECIMAL:BASE_HEX`.
A base é o endereço ao qual cada deslocamento em bytes é somado, com aritmética de 32 bits.
Com `--readonly-literals`, o analisador também pode resolver destinos lidos por `mov.w` ou `mov.l` quando
consegue calcular o endereço da leitura dentro da imagem e os dados desse endereço são imutáveis.
Quando `and` aplica uma máscara conhecida, imediata ou em registrador, e limita o índice a até
16 valores possíveis, a análise pode seguir os destinos sem uma tabela declarada na linha de comando.
Com `--report-flow`, o tradutor lista em stderr o endereço e o tipo de cada chamada ou salto indireto alcançado
pela análise. O resultado pode indicar um destino inferido na imagem (`local`), fora dela (`outside`),
desalinhado (`unaligned`) ou dependente de dados que o tradutor não conseguiu determinar (`dynamic`).
`candidates` lista vários endereços possíveis para o mesmo desvio.

| Pasta | Conteúdo |
|---|---|
| `app/` | executável do jogo |
| `builder/` | Recompiler, Developer e `ib-builder` |
| `translator/` | decodificador SH-4, análise e gerador de C++ |
| `native/` | sistemas definitivos (render, áudio, entrada, saves, lógica elevada) |
| `system/` | serviços do console usados pelo jogo |
| `legacy/` | interpretadores e leitor de GDI, só para validação e para o Builder |
| `runtime/` | interfaces entre o jogo e o sistema |
| `config/` | endereços, fronteiras e metadados por versão do disco |
| `tools/`, `tests/` | extração, análise, distribuição e testes |

Documentos: `ARCHITECTURE.md` (arquitetura), `AGENTS.md` (regras para agentes de IA), `docs/planos/` e
`docs/relatorios/` (planos e relatórios por etapa), `docs/LICENCAS.md` (licenças de terceiros).
Contribuições seguem as regras de `LEGAL.md`: nada de bytes, imagens ou dados do jogo no repositório.

---

## English summary

Illbleed (Sega Dreamcast, 2001) running **natively on PC**, with no emulator. The Recompiler translates the SH-4 game
code to C++ and compiles it on your PC from **your own disc** (USA, GDI or CHD). This repository contains no game data.
**State: pre-release (0.15.x)**: the game boots, plays its opening and reaches the controllable area with sound, Vulkan
and saves. Everything the game runs is C++, with no interpreter; the full campaign has not been checked yet.
Download the package from [Releases](../../releases).
**Settings:** press **Esc**, **F1**, **F10** or the gamepad's **Back** button in the game: display mode, window size,
aspect ratio, 60 frames per second, VSync, internal resolution, volume, key and button bindings, stick dead zone and quit to desktop.
**Version:** the main menu shows the version of the game, and a line when there is a newer one. At the start the game
reads the public list of releases of this repository on GitHub; it sends nothing about you or the PC and installs nothing.
Turn it off in the settings. It never does this inside RecompLauncher.
**Found a problem?** Press **F5** in the game when it happens, play a few more seconds and press **F5** again. The game
shows the folder of the report to send (`bugs\bug-<number>\`). Nothing is sent over the internet.
**Slow game?** Also send the two text files of the `logs` folder, inside the game's folder: `illbleed.log` (the last time
you played) and `illbleed-anterior.log` (the time before). When the graphics card cannot be used, the game says so on the
screen, with the reason.

License: MIT (`LICENSE`).
