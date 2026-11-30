# IB13 — Render Vulkan (com recuo para software)

**Resultado: concluída em 29/11/2026.** O software e o Vulkan executam a mesma lista de comandos de
render, construída a partir da lista de exibição do TA. As comparações cobrem quadros, contra o
outro backend e contra o Flycast, e desempenho. Um quadro que o Vulkan não consegue renderizar
volta para o software.

## Lista de comandos (`native/include/ib/render_list.hpp`)

Cada quadro tem:
- triângulos em ordem de desenho: fundo, opacos, punch-through e translúcidos na ordem do
  modelo;
- coordenadas de tela, `1/w`, UV e cores;
- culling já resolvido e sombreamento plano aplicado;
- estado por desenho: profundidade, escrita, mistura, instrução de textura, deslocamento,
  névoa, filtro, corte e espelhamento;
- texturas decodificadas para RGBA8 com todos os níveis de mipmap;
- parâmetros do quadro: referência de alfa, cores e tabela de névoa e densidade.

`pvr::buildRenderList` monta a lista a partir do mesmo `DisplayList`, da mesma cópia dos
registradores e da mesma VRAM do rasterizador. `pvr::render(..., backend)` entrega a lista ao
backend e grava o resultado no framebuffer. Se o backend falhar, o software renderiza o quadro.
A refatoração não mudou o software: o primeiro quadro (IB05) e as quatro capturas da IB06 deram
números idênticos.

## Backend Vulkan (`native/vulkan_backend.*`, `ib_native_vulkan`)

- Vulkan 1.3 com renderização dinâmica e alvos fora da tela: cor RGBA8 e profundidade D32.
- Um pipeline por modo de mistura, com os fatores do PowerVR2 mapeados diretamente. Comparação e
  escrita de profundidade são estado dinâmico.
- No vertex shader, `w = 1/z` dá a mesma interpolação com correção de perspectiva do software.
  O `z` é interpolado sem perspectiva e gravado como `z/(1+z)`, uma função monotônica que mantém
  as oito comparações do modelo.
- No fragment shader: instruções de textura, deslocamento, névoa por tabela e por vértice, e
  teste de alfa do punch-through.
- 18 amostradores (filtro × endereçamento U × V), com viés de LOD −1,5 e mipmaps.
- Shaders GLSL compilados com o `glslc` do Vulkan SDK e incorporados como SPIR-V
  (`cmake/embed_spirv.cmake`).
- `Illbleed.exe` usa Vulkan quando há GPU com Vulkan 1.3. `--software` força o recuo. O Builder
  liga o Vulkan quando encontra o Vulkan SDK.

## Evidência (RTX 5080)

| Ensaio | Resultado |
|---|---|
| `us_render_backends`: um a cada 10 quadros do roteiro da IB06, mesma lista nos dois backends | 129 quadros; pior 34,1 dB, média 65,2 dB; no máximo 0,09% dos pixels com canal mais de 32 níveis distante; nenhuma falha |
| `us_input_route_vulkan`: roteiro inteiro renderizado pelo Vulkan contra o Flycast | 28,6 / 25,5 / 25,6 / 30,5 dB nas quatro capturas, com 0 recuos (software: 28,6 / 25,5 / 25,6 / 30,5 dB) |
| `legacy_devices`: lista de comandos e recuo | fundo e triângulo num só desenho; um backend que falha deixa a VRAM igual à do software e conta 1 recuo |
| Jogo instalado pelo Builder com Vulkan | janela até o título com Enter |

| Desempenho por quadro (média) | ms |
|---|---|
| Software, 16 faixas em paralelo | 10,1 |
| Montagem da lista, com decodificação das texturas | 9,6 |
| Vulkan, com envio, render e leitura de volta | 12,5 |

**Tolerâncias** de `us_render_backends`: cada quadro comparado com pelo menos 30 dB e no máximo
2% dos pixels com diferença acima de 32. As diferenças restantes ficam em bordas de triângulos,
por regras de cobertura diferentes, e em traços finos do HUD.

## Limitações

- O Vulkan ainda é mais lento que o software, porque recria texturas e recursos a cada quadro e
  lê a imagem de volta para a VRAM. Um cache de texturas por conteúdo e a apresentação direta na
  janela são os próximos ganhos.
- Os volumes modificadores (sombras) continuam fora dos dois backends.
