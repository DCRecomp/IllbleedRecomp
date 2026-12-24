# Arquitetura-alvo — Illbleed Recompiled

**Estado:** esqueleto da IB00. As decisões que dependem do disco são preenchidas na IB01.

## Objetivo final

Um executável nativo (`Illbleed.exe`, Windows x64 e depois Linux) gerado na máquina do jogador a partir do disco dele:
o código SH-4 do jogo traduzido para C++20 e todos os subsistemas do console substituídos por sistemas nativos do PC,
sem BIOS, sem interpretador e sem simulação de hardware no produto.

## Estratégia em três camadas

1. **legacy/**: o que serviu para chegar ao jogo e hoje só valida: interpretadores e leitor de GDI. Não entra no
   `Illbleed.exe` desde a IB15.3. Os serviços do console usados pelo jogo ficam em **system/** e encolhem até sair.
2. **transitional/**: adaptadores entre o código do jogo (guest) e os sistemas nativos, com provedores `legado` e
   `nativo` lado a lado.
3. **native/**: sistemas definitivos; cada um vira padrão só com equivalência comprovada, e o legado sai do produto.

## Componentes

| Componente | Pasta | Papel |
|---|---|---|
| Extrator | `tools/extractor` (`ib-extract`) | lê a imagem, confere o executável de boot pelo SHA-256, extrai os dados de execução |
| Tradutor | `translator/` (`ib-recomp`, `ib-disasm`) | decodificador SH-4, análise de funções, gerador de C++20 |
| Runtime | `runtime/` | suporte ao código gerado; encolhe até sair do produto |
| Sistemas nativos | `native/` | arquivos, tempo, controles, saves, vídeo, áudio, render, gameplay elevado |
| Jogo | `app/` | host SDL3 e `Illbleed.exe` |
| Builder | `builder/` | `Illbleed-Recompiler.exe`, `Illbleed-Developer.exe`, `ib-builder` |
| Configuração | `config/` | hashes, endereços e fronteiras por versão (só metadados) |

## Decisões iniciais

| # | Decisão | Motivo |
|---|---|---|
| D1 | C++20, CMake, MSVC e Clang | o mesmo dos projetos de referência |
| D2 | SDL3 para janela e entrada; Vulkan com recuo para software | padrão DCRecomp e Recomp Standards |
| D3 | Flycast como oráculo externo; nada de GPL no produto | licença MIT |
| D4 | Versão-alvo única primeiro, identificada pelo SHA-256 do executável de boot | a definir na IB01 |
| D5 | Formatos de entrada: GDI, CUE/BIN, CHD, CDI, também em .zip/.7z | Recomp Standards para Dreamcast |

## Prova de equivalência

Roteiros de entrada por passo de jogo, hash do estado lógico por passo, quadros de referência e traces comparados com
o Flycast; cada troca de subsistema comparada com o caminho anterior. Detalhes por etapa nos planos.

## Critério operacional final

Campanha completa gravada e reproduzida com estados e saves iguais à referência, pacote sem dados do jogo, instalação
limpa pelo Builder e pelo RecompLauncher.
