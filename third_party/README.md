# Dependências e ferramentas de terceiros

Toda dependência de terceiros é registrada aqui com origem, licença, versão e justificativa (`LEGAL.md`).

## Incorporadas ao código

| Pacote | Origem | Licença | Versão | Uso |
|---|---|---|---|---|
| SDL3 (`third_party/SDL3`) | libsdl-org/SDL, cópia das fontes usadas pelo Blue Stinger | zlib (`third_party/SDL3/LICENSE.txt`) | 3.2.30 | controles e reconexão (IB10); compilado estático. Só `CMakeLists.txt`, `cmake/`, `include/`, `src/`, `build-scripts/` e `wayland-protocols/`; o pacote sai sem os scripts de manutenção e os projetos de outros sistemas |
| pl_mpeg (`third_party/pl_mpeg`) | phoboslab/pl_mpeg, cópia usada pelo Blue Stinger | MIT (`third_party/pl_mpeg/LICENSE`) | cabeçalho único | demux MPEG-PS e vídeo MPEG-1 dos filmes Sofdec (IB12) |
| stb_image (`third_party/stb`) | nothings/stb, cópia padrão usada pelo Blue Stinger | domínio público (licença no cabeçalho) | 2.30 | decodificar PNG dos pacotes de texturas do jogador (IB17.5), com símbolos internos |
| Vulkan-Headers (`third_party/vulkan/include`) | KhronosGroup, cópia dos headers do Vulkan SDK 1.4.363 (`vulkan.h`, `vulkan_core.h`, `vk_platform.h`, `vulkan_win32.h`, `vk_video/`) | Apache-2.0 OU MIT (`third_party/vulkan/LICENSE.md`) | 1.4.363 | compilar o renderizador e a janela Vulkan sem o Vulkan SDK; o `vulkan-1.dll` do driver é carregado em tempo de execução (IB14) |

## Baixados pelo Builder (opção "compilador portátil")

| Ferramenta | Origem | Licença | Versão | Uso |
|---|---|---|---|---|
| Zig | ziglang.org, conferido por SHA-256 | MIT; LLVM: Apache-2.0 WITH LLVM-exception; mingw-w64 e libc++ inclusos | 0.13.0 | compilador C/C++ sem o Visual Studio |
| CMake | Kitware (GitHub releases), conferido por SHA-256 | BSD-3-Clause | 3.30.5 | configuração |
| Ninja | ninja-build (GitHub releases), conferido por SHA-256 | Apache-2.0 | 1.12.1 | compilação |

## Usadas para preparar os pacotes de idioma

| Fonte | Origem | Licença | Versão | Uso |
|---|---|---|---|---|
| Noto Sans e Noto Sans CJK | notofonts, conferidas por SHA-256 (`third_party/fonts/noto/README.md`) | SIL OFL 1.1 | 2.015 e 2.004 | desenho das letras que o jogo não tem (IB17-L2); só os textos da licença ficam no repositório |

## Modelos de hardware

O som do AICA (IB14, `system/aica/aica_voice.*`) usa dados públicos da Yamaha: tempos do envelope, ADPCM, altura
e níveis. O filtro, o início do ataque e o monitor de envelope são modelos próprios. O Flycast (GPL-2.0) serve
só como oráculo externo de comparação, e nenhum código dele foi copiado ou adaptado.

## Código portado das referências MIT

| Origem | Licença | Arquivos |
|---|---|---|
| — | | nenhum ainda (cada arquivo portado traz cabeçalho de origem e é listado aqui) |
| Head Hunter Recompiled, revisão d519335 | MIT, aviso em translator/sh4/LICENSE.reference | translator/sh4/src/{decoder.cpp,decoder_table.inc}, translator/sh4/include/sh4/{ops.hpp,op_enum.hpp}, tests/unit/sh4_decoder.cpp, translator/sh4/src/{cpu,state}.cpp, translator/sh4/include/sh4/{bus,cpu}.hpp e tests/unit/sh4_semantics.cpp |

## Ferramentas externas (não versionadas, não ligadas ao produto)

| Ferramenta | Licença | Uso |
|---|---|---|
| Flycast | GPL-2.0 | oráculo externo de comparação |
| Ghidra | Apache-2.0 | análise estática SH-4 |
| recomp-BStinger (`bs-extract.exe`) | MIT | segunda implementação na forense (IB01) |

O extrator usa Python 3 para abrir cont?ineres, chdman (MAME 0.289 no teste) como processo externo para CHD e 7-Zip para 7z. Nenhuma dessas ferramentas ? redistribu?da pelo alvo CMake. ZIP usa a biblioteca padr?o do Python.


