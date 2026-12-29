# IB17: edições Original e Remastered

**Situação: em andamento.** A etapa sai em PRs pequenos, um por subetapa do
[plano até a partida](../planos/PLANO-ATE-A-PARTIDA.md).

| Subetapa | Situação |
|---|---|
| IB17.0 Perfil da edição | feita (24/12/2026) |
| IB17.1 Escolha no instalador | feita (24/12/2026) |
| IB17.2 Linha PC SETTINGS na tela OPTIONS | feita (24/12/2026) |
| IB17.3 Imagem larga | feita (24/12/2026) |
| IB17.4 Suavização, filtro, sombra e níveis | feita (24/12/2026) |
| IB17.5 Texturas em alta definição | feita (27/12/2026) |
| IB17.6 60 imagens por segundo nas duas edições | feita (28/12/2026) |
| IB17.7 Câmera e controles modernos | pendente |
| IB17.8 Filmes, músicas e legendas | pendente |
| IB17.9 Estabilização | pendente |

## IB17.0: perfil da edição

### 1. Objetivo e escopo

Um só jogo com dois perfis. A edição escolhe com que configurações o jogo começa. Ela nunca muda regras, saves ou uma
configuração que o jogador já tem.

- A Original começa como sempre foi: 640x480, uma vez a resolução do Dreamcast.
- A Remastered começa com o dobro da resolução e janela de 1280x960. As próximas subetapas ligam mais coisas nela.
- Uma instalação de antes das edições vale como Original.

### 2. Arquivos alterados

- `native/.../game_settings.*`: `Edition`, `Installation` (o `instalacao.toml`), `GameSettings::defaults` e
  `usePictureOf`.
- `builder/builder_core.*`: `installationFor` decide o que a instalação nova guarda. `builder/main_cli.cpp`:
  `--edicao original|remastered`.
- `app/illbleed_main.cpp`: lê a edição ao abrir. `app/settings_menu.*`: linha "Usar os padrões da Original" ou "da
  Remastered" na página Vídeo.
- `tests/unit/builder_choices.cpp` (`builder_choices`) e `tests/unit/game_settings.cpp`.

### 3. Evidências e decisões

- **Trocar de edição não mexe no que é do jogador.** O jogo grava todas as configurações no primeiro uso. Por isso, instalar
  a Remastered sobre uma Original já usada mantém a imagem que estava. A linha nova do menu aplica a imagem da edição
  quando o jogador quer, sem tocar em volume, controles, modo de tela ou renderizador.
- **O que não foi escolhido fica.** Atualizar sem dizer a edição mantém a que estava. Trocar o lugar dos saves mantém a
  edição, e o contrário também.
- **Valor desconhecido** no `instalacao.toml` vira Original, com aviso.

### 4. Comandos e resultados

```
ctest builder_choices  -> instalação nova, antiga (sem edição), troca de edição e de lugar dos saves
ctest game_settings    -> ida e volta do arquivo, padrões das duas edições, valor desconhecido, linha do menu
```

### 5. Comparação com a referência

O Blue Stinger tem as duas edições no mesmo programa, com padrões diferentes. A ideia é a mesma. O código é novo.

### 6. Riscos e limitações

- Quem troca de edição sobre uma instalação usada precisa da linha do menu para ver a imagem nova.

### 7. Dados privados não versionados

Nenhum novo.

### 8. Critérios de saída

- [x] Trocar de edição preserva saves e configurações.

### 9. Próximos passos

IB17.1: escolha da edição no instalador e na Recomp Store.

## IB17.1: escolha no instalador

### 1. Objetivo e escopo

Escolher a edição ao instalar: na janela do instalador, pela linha de comando e pela Recomp Store. A escolha do idioma, que
o plano põe junto, fica para a IB17-L, porque ainda não há outro idioma para escolher.

### 2. Arquivos alterados

- `builder/main_gui.cpp`: lista "Edição" abaixo da pasta de instalação.
- `builder/builder_core.cpp`: compila com caminhos relativos, para o link funcionar numa pasta com acento.
- `tools/dist/recomplauncher.json`: opção "Remastered edition" (desligada). Sem ela, a Store instala a Original.

### 3. Evidências e decisões

- **A lista mostra o que a pasta já tem.** Ao escolher uma pasta com o jogo instalado, a lista vai para a edição dele.
  Uma instalação de antes das edições aparece como Original.
- **Pasta com acento.** O link falhava com o Visual Studio (LNK1181) quando o caminho tinha letras como ç ou ã. O defeito já
  existia nas versões publicadas. Apareceu porque as pastas de teste se chamavam "Edição Original" e "Edição Remastered".
- **A Original é a escolha inicial** numa pasta nova, porque é o jogo como sempre foi.

### 4. Comandos e resultados

Do zip do pacote, com o jogo em pastas com acento e espaço:

| Instalação | Resultado | Tempo |
|---|---|---|
| Original, pasta nova | instalada e conferida | 434 s |
| Remastered, pasta nova | instalada e conferida | 429 s |
| Remastered sobre a Original | trocou a edição; save e volume do jogador mantidos | 1334 s |
| Atualização sem dizer a edição | continuou Remastered; save e volume mantidos | 529 s |

Os tempos foram medidos com outros programas pesados no mesmo PC.

### 5. Comparação com a referência

O instalador do Blue Stinger também mostra as duas edições. O código é novo.

### 6. Riscos e limitações

- A opção da Recomp Store foi conferida no arquivo e com os mesmos argumentos na linha de comando. A tela da própria Store
  não foi aberta.

### 7. Dados privados não versionados

As instalações de teste ficam em `tmp/`.

### 8. Critérios de saída

- [x] Instalação limpa das duas edições a partir do zip.
- [ ] Idioma no instalador: IB17-L.

### 9. Próximos passos

IB17.2: linha PC SETTINGS na tela OPTIONS.

## IB17.2: linha PC SETTINGS na tela OPTIONS

### 1. Objetivo e escopo

Abrir as configurações do PC pela tela OPTIONS do próprio jogo, com o direcional e o botão A, além da tecla Esc.

- Vem ligada na Remastered e desligada na Original. O menu e a Recomp Store ligam e desligam nas duas.
- A linha fica entre PICTURE TUNING e EXIT.

### 2. Arquivos alterados

- `native/options_line.*` (`OptionsLine`): o que o jogo recebe do controle e o desenho da linha.
- `system/pvr/pvr_render.*` e `system/bus/boot_bus.*`: `RenderEdit`, um ponto para mudar a lista de desenho de um quadro.
- `native/game_settings.*`, `app/settings_menu.*`, `app/illbleed_main.cpp`, `tools/dist/recomplauncher.json`: a opção.
- `config/ib17_route_options_us.txt`, `tests/unit/options_line.cpp`, `tests/integration/ib17_options_line.cpp` e
  `ib_dev_shots.cpp` (só para desenvolvimento).

### 3. Evidências e decisões

- **O jogo não sabe da linha.** Nenhuma memória dele é escrita. A linha entra só na lista de desenho, com as letras que a
  textura do jogo já tem na memória de vídeo. Nenhuma imagem nova vai no pacote.
- **O controle na linha não chega ao jogo.** Subir, descer e A sobre a linha ficam com ela até o botão ser solto. A gravação
  de uma sessão guarda o que o jogo recebeu, então ela é reproduzida igual com a linha ligada ou desligada.
- **Sem a linha na tela, tudo passa para o jogo.** Vale com a opção desligada e quando um quadro cai para o desenho por
  software, que não tem lista de desenho.

### 4. Comandos e resultados

```text
options_line       -> cursor, botões presos na linha, opção desligada, quadro por software: ok
ib17_options_line  -> com a linha, a tela muda e o jogo não; sem a opção, tudo igual: ok
game_settings      -> a opção vai e volta do arquivo, com o padrão de cada edição: ok
```

### 5. Comparação com a referência

O Blue Stinger tem a mesma ideia ("PC SETTINGS" no menu do jogo). O código é novo.

### 6. Riscos e limitações

- Só aparece com o Vulkan.
- As letras vêm da textura em inglês. Com a tela traduzida, a linha precisa de texto próprio (IB17-L).

### 7. Dados privados não versionados

As imagens de conferência ficam em `tmp/`.

### 8. Critérios de saída

- [x] Navegação por teclado e controle.
- [x] Original igual com a linha desligada.

### 9. Próximos passos

IB17.3: imagem larga.

## IB17.3: imagem larga (16:9)

### 1. Objetivo e escopo

Mostrar mais do mundo dos lados numa tela larga, sem esticar a imagem e sem mudar o jogo.

- `[tela] proporcao` tem três valores: `4:3`, `16:9` e `preencher` (estica a imagem de 4:3, como antes).
- A Remastered começa em 16:9 e a Original em 4:3. As duas podem trocar no menu Vídeo.

### 2. Arquivos alterados

- `system/pvr/wide_picture.*`: as regras do que é desenhado plano sobre a imagem.
- `system/pvr/pvr_render.*`, `system/bus/boot_bus.*`: 107 colunas a mais de cada lado (854x480 na escala 1x).
- `native/include/ib/picture_area.hpp`, `native/vulkan_present.*`, `native/game_settings.*`, `app/settings_menu.*`,
  `app/illbleed_main.cpp`: a janela e a opção.
- `tests/unit/wide_picture.cpp` (`wide_picture`), `tests/integration/ib17_wide.cpp` (`ib17_wide`) e `ib_dev_shots.cpp` (só
  para desenvolvimento).

### 3. Evidências e decisões

- **O mundo já existe fora do 4:3.** O jogo manda desenhar a parte 3D além das bordas. A imagem larga só deixa de cortar.
  Nenhum endereço do jogo é mudado.
- **O console continua com a imagem dele.** O meio da imagem larga vai para a memória de vídeo, ponto por ponto igual à de
  4:3. O jogo é o mesmo em todos os campos, e uma gravação feita em 16:9 é reproduzida igual em 4:3.
- **Três regras para o que é plano.** Escurecer ou clarear a tela inteira cobre também os lados. Um pedaço do mostrador
  guardado ao lado da imagem de 4:3 continua escondido. O resto do mostrador e as telas 2D ficam no meio.
- **Um desenho que o jogo usa como textura não muda de tamanho.**
- **Transparências dos lados.** Uma faixa que só aparece nas colunas novas é ordenada pela distância dela ali. A ordem do meio
  é a mesma de 4:3.
- **As fases foram abertas direto.** O jogo guarda uma tabela com o lugar de partida de cada fase. A ferramenta de
  desenvolvimento troca o lugar de partida de um jogo novo, e o próprio jogo faz a entrada normal da fase.

### 4. Comandos e resultados

```text
wide_picture   -> regras do que é plano, meio igual ao 4:3, ordem dos lados, textura sem mudança: ok
ib17_wide      -> mesmo jogo em 3089 campos; 2166 imagens largas, 1949 com algo dos dois lados: ok
game_settings  -> a opção vai e volta do arquivo, com o padrão de cada edição: ok
```

Olhado em imagem, em 16:9, com o jogo compilado e o desenho por software:

| O quê | Resultado |
|---|---|
| Parque | cenário até as bordas, mostrador no meio |
| Seis fases (HB, HC, HS, HT, HK, HM), cerca de um minuto andando em cada uma | cenário até as bordas, com um combate na HS; nenhum erro e nenhum acesso a aparelho desconhecido |
| Cenas de menu, jornal, situação, itens e créditos | no meio, com os lados pretos |

### 5. Comparação com a referência

O Blue Stinger tem imagem larga por outro caminho. O código daqui é novo.

### 6. Riscos e limitações

- Das fases só foi vista a entrada. Salas internas, chefes e cenas de história não foram vistos em 16:9.
- Algumas cenas do jogo não foram olhadas: 28, 29, 30, 32, 35 e 37. A 14 e a 31 encerram o jogo quando abertas fora de hora;
  com as regras do jogador, a saída termina bem.
- Objetos que o jogo deixa de desenhar fora do 4:3 podem surgir nas bordas. No parque isso não acontece. Nas fases, nada
  sumiu nas imagens vistas.

### 7. Dados privados não versionados

As imagens de conferência ficam em `tmp/`.

### 8. Critérios de saída

- [x] O jogo é igual com e sem a imagem larga.
- [x] Cena e mostrador separados no parque, na entrada das seis fases e nas telas de menu vistas.
- [ ] Todas as telas da campanha: IB16.6, na partida gravada.

### 9. Próximos passos

IB17.4: suavização, filtro, sombra e níveis.

## IB17.4: suavização, filtro, sombra de contato e níveis

### 1. Objetivo e escopo

Dar à edição Remastered e ao menu das duas edições melhorias de imagem independentes, além de níveis prontos:

- **Níveis (`[render]`):** Original (`1x`, sem suavização, filtro `1x`, sem sombra), Leve (`2x`, sem suavização, filtro
  `4x`, sem sombra), Média (`2x`, `4x`, `16x`, sem sombra — padrão da Remastered), Alta (`3x`, `4x`, `16x`, com sombra)
  e Personalizada.
- **Limites da placa:** valores acima do que a placa de vídeo suporta são reduzidos no desenho e avisados no menu.
- **Recomp Store:** `tools/dist/recomplauncher.json` ganhou as opções `16:9`, `smoothing`, `texture_filter` e
  `contact_shadow`.

### 2. Arquivos alterados

- `native/vulkan_backend.*`, `native/shaders/pvr.frag`, `screen.vert`, `contact.frag`, `contact_blend.frag` e os
  respectivos cabeçalhos SPIR-V gerados (`cmake/spirv_list.cmake`, `cmake/check_spirv.cmake`).
- `native/game_settings.*`, `app/settings_menu.*`, `app/illbleed_main.cpp`, `tools/dist/recomplauncher.json`.
- `system/bus/boot_bus.*`, `system/pvr/pvr_render.*`, `native/include/ib/render_list.hpp`, `native/include/ib/vk_loader.hpp`.
- `tests/unit/picture_quality.cpp` (`ib_picture_quality_tests`), `tests/unit/game_settings.cpp`,
  `tests/unit/wide_picture.cpp`, `tests/integration/ib_dev_quality.cpp`, `tests/integration/render_list_file.hpp`.

### 3. Evidências e decisões

- **Sem melhorias, a imagem é a mesma do console.** O teste `ib_picture_quality_tests` compara o caminho novo com
  `VulkanBackend::render` e também depois de desenhar um quadro com todas as melhorias ligadas.
- **Sombra de contato em telas 2D (defeito pego pelo teste).** O primeiro teste falhou em `"a 2D screen gets no shadow"`
  porque a borda de 1 pixel entre dois painéis planos deixava um vizinho em profundidade diferente. O shader
  `contact.frag` passou a pular qualquer pixel cujas inclinações escolhidas em X e Y sejam planas em profundidade
  (`abs(dx.z) <= here.z * 1e-5 && abs(dy.z) <= here.z * 1e-5`). Depois disso, os 26 pontos do teste passaram e o teste
  na tela 2D real do jogo (`p002450.list`, Visitor Status) não alterou nenhum pixel (`max_diff = 0`).
- **Sombra respeita neblina e transparências.** A barra de status sobre a sombra mantém a cor original, e neblina espessa
  cobre a sombra.

### 4. Comandos e resultados

Na RTX 5080 (até 8 amostras, anisotropia 16):

```text
check_spirv.cmake            -> SPIR-V up to date
ib_picture_quality_tests     -> 26/26 ok (picture quality ok)
```

Custo medido em listas reais do jogo com `ib_dev_quality` (melhor de 20 quadros):

| Cena | Original (1x) | Leve (2x, 4x) | Média (2x, 4x AA, 16x) | 2x, 4x AA, 16x, sombra | Alta (3x, 4x AA, 16x, sombra) |
|---|---|---|---|---|---|
| Parque 3D (`p001900.list`) | 0,20 ms | 0,56 ms | 0,76 ms | 0,87 ms | 1,75 ms |
| Visitor Status 2D (`p002450.list`) | 0,11 ms | 0,47 ms | 0,62 ms | 0,64 ms | 1,29 ms |

No parque 3D, a sombra de contato alterou 2,75% dos pixels (diferença máxima 12, média 0,054), sem mexer nas barras de
status. Na tela Visitor Status 2D, 0% dos pixels mudaram.

### 5. Comparação com a referência

O Blue Stinger tem melhorias parecidas no Vulkan. Os shaders, os níveis e os testes daqui são novos.

### 6. Riscos e limitações

- Só foi medido numa RTX 5080. Placa integrada e PC fraco ficam para a IB17.9.
- A sombra de contato não foi inspecionada em fases avançadas, salas escuras ou chefes (IB16.6).
- O arquivo `recomplauncher.json` não foi aberto na interface da própria Recomp Store.

### 7. Dados privados não versionados

As listas e imagens de comparação ficam em `tmp/rel170/`.

### 8. Critérios de saída

- [x] Opções independentes, testadas isoladas e em conjunto (`ib_picture_quality_tests`, `game_settings`).
- [ ] Nível seguro validado em placa integrada: IB17.9.

### 9. Próximos passos

IB17.5: pacotes de texturas em alta definição.

### 10. Sombra de contato mais leve (29/12/2026)

Na placa integrada, a sombra custava quase tanto quanto o resto da imagem. Agora ela é feita em três passos:

1. `contact_depth.frag` copia a profundidade para uma imagem pequena, com um ponto a cada 2x2 pixels (em `1x`, um por
   pixel). Ler essa cópia é bem mais barato que ler a profundidade grande e suavizada.
2. `contact.frag` calcula a sombra só nesses pontos, com as mesmas 16 leituras de antes.
3. `contact_blend.frag` amplia a sombra: cada pixel usa só os pontos vizinhos que estão na mesma superfície, pela
   profundidade em tamanho cheio (até 5% de diferença). Assim a sombra não passa da borda dos objetos. Pixels em que a
   cor não mudaria são pulados.

Jogo na placa integrada (AMD Radeon do Ryzen 7 9700X), janela de 1920x1080, entrada do parque, sombra ligada:

| Configuração | Campos por segundo | Placa por imagem | Desenho por imagem |
|---|---|---|---|
| `2x`, `4x`, `16x`, antes | 32,1 | 26,9 a 27,1 ms | 29,5 a 29,6 ms |
| `2x`, `4x`, `16x`, depois | **59,9 a 60,1** | 14,2 a 14,4 ms | 15,4 a 15,7 ms |
| Alta (`3x`, `4x`, `16x`), antes | 19,0 a 19,4 | 48,3 a 49,3 ms | 50,2 a 51,2 ms |
| Alta (`3x`, `4x`, `16x`), depois | 25,5 a 28,8 | 30,8 a 34,6 ms | 33,1 a 37,4 ms |

O limite para 60 é 16,7 ms, então em `2x` a folga é de cerca de 1 ms. As medições não foram limpas: outro projeto
compilava ao mesmo tempo (antes e depois), sem usar essa placa. Nas linhas de `2x`, a opção de 60 imagens por
segundo estava desligada; ligada, o resultado depois foi o mesmo (60,0; placa 14,4 ms). Na Alta, estava ligada.

Só o desenho da imagem, em lista gravada do parque (`p001900.list`, melhor de 20, mesma placa):

| Qualidade | Sem sombra | Com sombra, antes | Com sombra, depois |
|---|---|---|---|
| `1x` | não medido à parte | 1,8 a 1,9 ms | 2,0 ms |
| `2x`, `4x`, `16x` | 9,5 ms | 16,4 ms | 11,3 a 11,6 ms |
| `3x`, `4x`, `16x` | 20,0 ms | 38,5 ms | 24,5 ms |

- **Desligada, nada muda:** 10 imagens de cada edição iguais byte a byte (Original `1x`; Remastered `2x`, `4x`,
  `16x`, em 16:9). O padrão, os níveis e as opções salvas não foram tocados.
- **Ligada, muda pouco:** diferença máxima de 13 em 255 no parque em `2x`, 12 em `3x` e 25 na entrada de uma fase, em
  até 0,0074% dos pixels acima de 10. Em `1x`, no máximo 1. Menus e telas 2D ficam iguais.
- **Teste novo:** `testContactLarge` confere `2x`, `3x` e `4x`: força parecida com a de `1x` (até um quinto de diferença),
  nenhum ponto mais claro, nada além da borda da caixa, chão vazio e tela 2D iguais.
- **Limites:** em `2x`, a sombra bem no pé do objeto fica cerca de 15% mais suave. Em `1x`, o passo a mais custa perto de
  0,15 ms. Fases avançadas, chefes e outras placas integradas não foram vistos.

## IB17.5: pacotes de texturas em alta definição

### 1. Objetivo e escopo

Permitir pacotes de texturas em alta definição fora do repositório, reconhecidos pelo conteúdo da textura e não pelo
endereço na VRAM. Sem pacote compatível, a imagem permanece igual à do console. Alvos desenhados para uso como textura
continuam fora da substituição.

### 2. Arquivos alterados

- `native/include/ib/texture_replacement.hpp`, `native/texture_replacement.cpp`: identidade por dimensões e ARGB,
  compatibilidade inteira e cadeia de mipmaps. `TextureReplacer` guarda o trabalho feito: identifica e prepara cada
  textura uma vez, em outra linha de execução, dentro de um limite de memória.
- `native/include/ib/texture_packs.hpp`, `native/texture_packs.cpp`: descoberta em `mods/<pacote>/texturas`,
  decodificação de PNG sob pedido, limite por arquivo e rejeição de arquivos inválidos.
- `native/vulkan_backend.cpp`: as texturas na placa também têm limite (1 GiB); as sem uso saem primeiro.
- `system/pvr/pvr_render.*`, `system/bus/boot_bus.*`, `app/illbleed_main.cpp`: aplicação somente na imagem da tela,
  com o provedor opcional. Se a placa não aguentar o pacote, o quadro sai com as texturas originais.
- `tests/integration/us_perf_route.cpp`: opção `--mods`, tempo da substituição por quadro e nome da placa.
- `tests/unit/texture_replacer.cpp`, `tests/unit/texture_packs.cpp`, `tests/CMakeLists.txt`,
  `native/CMakeLists.txt`, `system/CMakeLists.txt`,
  `CMakeLists.txt`, `third_party/README.md` e `third_party/stb/stb_image.h`.

### 3. Evidências e decisões

- **Conteúdo, não endereço.** O teste sintético usa uma textura 2x2 e um PNG 4x4 com a mesma cor; a substituição muda
  as dimensões e a cadeia de mipmaps, e sem pacote a lista original e a chave ficam intactas.
- **Sem dados do jogo no repositório.** Os PNGs do teste são gerados pelo próprio teste em uma pasta temporária e
  removidos no fim. O header `stb_image.h` é a cópia padrão do Blue Stinger, com SHA-256
  `594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3`.
- **Referência da IB15.** A referência antiga (`tmp/rel156/refs-cceaf23.txt`) já diferia na base `6df1c83` por causa das
  mudanças de imagem da IB17.3/17.4. Uma referência nova foi capturada no commit base `6df1c83`
  (`tmp/rel175/refs-6df1c83.txt`) e a IB17.5 passou com `lines=40 differing=0`. A referência antiga foi preservada e
  `tmp/rel156/refs.txt` foi atualizado para a base atual.

- **Custo por quadro (corrigido em 27/12/2026).** A primeira versão (`8b2d680`) identificava todas as texturas em cada
  quadro, mesmo sem pacote, e com pacote refazia mipmaps e chaves em cada quadro. A medição confirmou os dois
  problemas. Agora, sem pacote, o renderizador nem recebe o substituidor. Com pacote, a identidade fica guardada pela
  chave de conteúdo da textura: quando o jogo troca o conteúdo no mesmo endereço, a chave muda e a troca antiga não
  aparece. A textura original é mostrada até a nova ficar pronta.
- **Memória.** As texturas prontas ocupam no máximo 1 GiB; as usadas há mais tempo saem primeiro, e as do quadro atual
  e do anterior nunca saem. Quando uma cena pede mais que o limite, o resto dela fica com a textura original, sem
  decodificar de novo a cada quadro. Antes, 53 texturas do pacote 4x eram recusadas para sempre.
- **Negativo.** Quatro quebras propositais fizeram `texture_replacer` falhar: trabalhar sem pacote, guardar pelo
  tamanho e não pelo conteúdo, identificar em cada quadro e ignorar o limite de memória. O teste inclui conteúdo que
  muda no mesmo endereço, pelo mesmo caminho do jogo (`renderPixels`).
- **Jogo aberto.** `Illbleed.exe` na edição Remastered (16:9, 2x, MSAA 4x, filtro 16x), com o pacote sintético 4x, na
  rota do parque: capturas da tela com cenário, personagem e mostrador trocados, a 60 campos por segundo. Sem o pacote,
  a mesma cena aparece com as texturas do jogo.

#### Medições

Release, rota do parque, resolução interna 2x, render em paralelo, três repetições em sequência com o PC ocioso
(Ryzen 7 9700X). Média das três rodadas e pior quadro entre elas, em ms. Os pacotes são sintéticos, com 148 texturas
geradas por programa: 4x com 559 MB em PNG e 2x com 155 MB. "Substituição" é o tempo de CPU da função que troca as
texturas, por imagem desenhada.

| Caso (RTX 5080) | Quadro: média | Quadro: pior | Substituição: média | Substituição: pior |
|---|---|---|---|---|
| Base `6df1c83`, 3000 campos | 4,90 | 32,3 | não existe | não existe |
| Sem pacote, antes (`8b2d680`) | 6,79 | 42,6 | 4,66 | 10,2 |
| Sem pacote, depois | 4,92 | 26,5 | 0 | 0 |
| Base `6df1c83`, 1700 campos | 4,30 | 29,3 | não existe | não existe |
| Pacote 4x, antes | 35,15 | 402 | 54,95 | 371 |
| Pacote 4x, depois | 5,49 | 38,4 | 0,0035 | 0,154 |
| Pacote 2x, antes | 24,2 | 281 | 37,0 | 234 |
| Pacote 2x, depois | 4,59 | 27,8 | 0,0033 | 0,051 |

| Caso (AMD Radeon integrada), 1700 campos | Quadro: média | Quadro: pior | Substituição: média | Substituição: pior |
|---|---|---|---|---|
| Base `6df1c83` | 4,42 | 32,2 | não existe | não existe |
| Sem pacote, depois | 4,36 | 31,7 | 0 | 0 |
| Pacote 4x, depois | 5,54 | 39,4 | 0,0030 | 0,087 |
| Pacote 2x, depois | 4,66 | 34,9 | 0,0033 | 0,050 |

O pior quadro também aparece na base: são as pausas de carga do jogo. O estado do jogo e o som saíram iguais em todos os
casos; sem pacote, a memória de vídeo também saiu igual à da base na mesma placa. Para medir a placa integrada foi
usada uma compilação temporária, que só mudava a escolha da placa. O uso máximo com o pacote 4x foi de 1023 MiB, sem
nenhuma textura recusada.

### 4. Comandos e resultados

```text
cmake --build tmp/rel175/build -j 2       -> build completo sem erros
ib_texture_replacer_tests                 -> texture replacer ok
ib_us_perf_route ... --scale 2 --mods X   -> tabelas acima
ib15_refs check ... refs-6df1c83.txt      -> lines=40 differing=0, references ok
```

A suíte completa (98 testes) roda no commit final; o resultado e o commit ficam no PR 24.

### 5. Comparação com a referência

Não houve comparação com o Blue Stinger nesta subetapa. Os testes usam apenas imagens sintéticas.

### 6. Riscos e limitações

- Só pacotes sintéticos foram testados; pacotes de jogadores com texturas reais ainda não foram inspecionados.
- Só a rota do parque foi medida; fases e combates não.
- A placa integrada foi medida junto de um processador forte; um PC fraco inteiro fica para a IB17.9.
- Preparar uma textura 4x leva cerca de 65 ms em segundo plano (pior caso, 258 ms). Ao entrar em uma cena nova, as
  texturas originais aparecem por até cerca de 2 segundos antes das novas (estimativa pelo custo de cada uma).
- Com um pacote grande, o jogo usa até 1 GiB a mais de memória, e a placa também.
- A referência da IB15 foi atualizada para a base `6df1c83`; a referência de `cceaf23` ficou em
  `tmp/rel156/refs-cceaf23.txt`.

### 7. Dados privados não versionados

Nenhum disco, executável, textura do jogo, save ou captura de jogador foi versionado. Referências e captures ficam em
`tmp/`.

### 8. Critérios de saída

- [x] Identidade por conteúdo e fallback sem pacote.
- [x] Pacote sintético decodificado e aplicado na lista de render.
- [x] Sem pacote: custo zero e imagem igual à da base.
- [x] Com pacote: cada textura preparada uma vez, memória limitada e troca de conteúdo percebida.
- [x] Pacote sintético visto na tela do jogo.
- [x] Placa integrada medida.
- [ ] Pacote real de jogador inspecionado em jogo.

### 9. Próximos passos

IB17.6: 60 imagens por segundo nas duas edições, com opção no menu.

## IB17.6: 60 imagens por segundo

### 1. Objetivo e escopo

Onde o jogo desenha 30 imagens por segundo, a janela passa a mostrar 60: entre duas imagens do jogo entra uma feita pelo
port. A opção "60 quadros por segundo" fica na página Vídeo do menu, nas duas edições: ligada na Remastered, desligada na
Original. Acima de 60 está fora do escopo.

- Só a apresentação muda. Lógica, tempo, som, memória de vídeo, saves e gravações de sessão são os mesmos.
- Vale com placa de vídeo e com desenho por software.

### 2. Arquivos alterados

- `system/pvr/middle_picture.*`: faz a lista de desenho do meio a partir das duas do jogo.
- `system/machine/picture_flow.hpp`: decide que imagem cada campo mostra.
- `system/machine/hybrid_machine.cpp`, `system/bus/boot_bus.*`: desenham e mostram a imagem do meio.
- `native/include/ib/play_log.hpp`: `BetweenPace`, a pausa quando o PC não acompanha. `native/play_log.cpp`,
  `app/bug_recorder.*`, `native/include/ib/diagnostic_recording.hpp`: log e gravação do F5 contam as imagens do meio.
- `native/game_settings.*`, `app/settings_menu.*`, `app/illbleed_main.cpp`: configuração `tela/quadros_60`, linha do menu
  e uso no jogo.
- Testes: `tests/unit/middle_picture.cpp`, `tests/integration/ib17_smooth.cpp`, `tests/unit/play_log.cpp`,
  `tests/unit/game_settings.cpp`. Ferramenta de medição: `tests/integration/ib_dev_scenes.cpp`.

### 3. Evidências e decisões

- **A conta é feita no espaço da câmera.** A média das posições na tela entortava o que está perto. A média é da posição
  em três dimensões, depois projetada.
- **Cada peça acha a sua par na imagem anterior.** Sem par, ela segue o movimento do lugar (a câmera, calculada pelas
  peças paradas do cenário) ou o das peças vizinhas.
- **Corte de câmera não é misturado.** Se pouco da imagem já estava na anterior, aparece só a imagem do jogo.
- **Movimento rápido não parte o corpo.** Uma peça que anda de 120 a 320 pontos da tela só é aceita se encosta em outra já
  aceita, e não conta como prova de que o lugar é o mesmo. Antes disso, uma cabeça que balança (`HS08A`, evento 71)
  aparecia partida.
- **Texto, menu e mostrador** não são inventados: o que está parado fica igual.
- **O único filme do disco passa como vem.** Das imagens colhidas durante o filme com a opção ligada, todas (26 de 26)
  são iguais às de sem ela.
- **O controle não ficou mais lento.** Com a opção, a imagem do meio ocupa o campo em que a janela antes esperava o
  desenho. Em média, as imagens do jogo aparecem de 0,36 a 0,82 campo mais cedo do que sem a opção, e nenhuma aparece
  mais tarde. O plano previa um campo a mais.

#### Quando o PC não acompanha

As imagens do meio param e o jogo volta às 30 dele, na velocidade certa. O menu mostra "ligado (em pausa: o PC não
acompanha)" e o log diz quantas pausas houve (`between_paused`). A opção tenta de novo depois de 2 segundos; se falha, a
espera dobra até 64 segundos, e volta a 2 depois de 60 segundos bons.

Medido no jogo de verdade, do início ao título, com desenho por software e o jogo preso a poucos processadores do Ryzen 7
9700X. Velocidade média sem os 5 primeiros segundos (60 = certa):

| Processadores lógicos | Opção desligada | Opção ligada | O que aconteceu |
|---|---|---|---|
| 1, dividido com 2 programas pesados | 19,5 | 19,7 | já não aguentava o jogo; opção em pausa |
| 1, dividido com 1 programa pesado | 23,0 | 22,6 | o mesmo |
| 1 | 27,0 | 27,1 | o mesmo |
| 3 | 48,6 | 48,2 | o mesmo |
| 4 | 54,7 | 54,4 | o mesmo |
| 6 | 59,8 | 59,8 | o jogo cabe, as imagens do meio não: em pausa |
| 16 (todos) | não medido nesta tabela | 60,0 | 60 imagens no título |

- As diferenças entre as colunas ficam dentro da variação entre rodadas.
- Custo que sobra: cada nova tentativa em um PC que não aguenta dura poucos campos e pode dar um engasgo de até uns
  45 ms (com 6 processadores: 3 tentativas em 35 segundos, cada vez mais raras).
- **Monitor ou driver que limita as imagens** (imitado, 30 e 59 por segundo): o jogo segue a 60 campos por segundo com a
  opção ligada e desligada, sem falha de som a mais por segundo. O que não cabe no monitor não é mostrado.

### 4. Comandos e resultados

```text
ctest completo (Visual Studio, d08a374)     -> 107 de 107
compilador portátil: 2 testes de unidade     -> passaram; o jogo abre, título com 60 imagens
ib17_smooth check (no ctest)                -> smooth pictures ok
ib_dev_scenes, opção desligada x 0.15.3     -> 18 casos, 3.141 imagens e estados iguais
ib_dev_scenes, opção ligada x desligada     -> mesmo estado final em todas as cenas
```

A suíte completa rodou porque a mudança mexe na exibição, no desenho e no laço do jogo, e porque a branch recebeu a
`main`. Depois de `d08a374` só mudaram documentos, e ela não foi repetida. Não rodaram: a suíte com o compilador portátil
(só os dois testes acima) e a instalação pelo pacote, que é da próxima versão.

Medições com MSVC, RTX 5080 e Ryzen 7 9700X, 15 segundos por cena, sem outros programas. Trabalho por campo em ms: média
/ mediana / 95% / 99%. O limite para 60 é 16,7.

**Original, com placa**

| Cena | Imagens por segundo | Desligada | Ligada |
|---|---|---|---|
| Jogo novo | 60 → 60 | 6,02 / 5,67 / 9,18 / 9,83 | 4,82 / 4,98 / 7,11 / 8,29 |
| Fase 0 | 60 → 60 | 4,28 / 4,21 / 6,83 / 8,88 | 4,29 / 4,26 / 6,57 / 8,51 |
| Fase 1 | 60 → 60 | 4,61 / 4,59 / 7,01 / 8,68 | 4,67 / 4,82 / 6,42 / 7,51 |
| Fase 2 | 60 → 60 | 4,40 / 4,39 / 6,47 / 7,14 | 4,25 / 3,88 / 6,83 / 7,60 |
| Fase 3 | 60 → 60 | 4,66 / 4,69 / 7,21 / 9,10 | 4,79 / 4,56 / 7,47 / 8,47 |
| Fase 4 | 60 → 60 | 4,31 / 4,15 / 6,73 / 7,43 | 3,94 / 4,04 / 6,27 / 6,89 |
| Fase 5 | 60 → 60 | 4,03 / 4,23 / 6,00 / 6,88 | 4,08 / 4,15 / 6,38 / 7,22 |
| Casa e combate (`HB03A`, evento 10) | 30 → 60 | 4,33 / 4,30 / 8,01 / 8,65 | 4,88 / 4,85 / 7,47 / 7,99 |
| História (`HS08A`, evento 71) | 30 → 60 | 4,24 / 3,34 / 7,55 / 8,04 | 4,37 / 3,94 / 6,86 / 7,35 |
| História (`HC00A`, evento 216) | 24 a 31 → 48 a 60 | 4,90 / 5,35 / 7,03 / 7,48 | 4,95 / 5,09 / 6,87 / 7,34 |
| História (`HT11A`, evento 123) | 25 a 30 → 50 a 60 | 4,63 / 5,13 / 7,21 / 8,15 | 4,84 / 4,92 / 6,78 / 7,57 |

**Remastered, com placa** (as mesmas imagens por segundo)

| Cena | Desligada | Ligada | Ligada, qualidade máxima |
|---|---|---|---|
| Jogo novo | 6,21 / 5,89 / 8,66 / 9,20 | 6,18 / 5,76 / 8,88 / 9,45 | 6,49 / 5,89 / 9,17 / 9,91 |
| Fase 4 | 5,06 / 4,59 / 7,32 / 7,96 | 5,09 / 4,63 / 7,46 / 8,20 | 5,26 / 4,69 / 8,14 / 8,68 |
| `HB03A` | 5,11 / 4,73 / 8,40 / 8,92 | 5,12 / 4,99 / 7,84 / 8,28 | 6,04 / 6,34 / 8,92 / 11,04 |
| `HS08A` | 3,52 / 2,83 / 6,26 / 7,68 | 3,82 / 3,46 / 6,18 / 7,22 | 4,27 / 4,11 / 6,65 / 7,55 |
| `HC00A` | 4,26 / 4,48 / 6,71 / 7,46 | 4,55 / 4,51 / 6,89 / 7,82 | 5,09 / 4,90 / 6,90 / 7,50 |

**Original, por software**

| Cena | Desligada | Ligada |
|---|---|---|
| Jogo novo | 9,04 / 9,08 / 11,30 / 12,68 | 10,03 / 9,92 / 13,10 / 15,08 |
| Fase 0 | 8,37 / 8,11 / 12,50 / 14,87 | 8,95 / 8,78 / 13,19 / 14,96 |
| Fase 3 | 9,72 / 9,57 / 13,51 / 15,32 | 9,50 / 9,40 / 13,36 / 15,64 |
| Fase 4 | 6,24 / 6,00 / 7,95 / 9,11 | 6,28 / 6,15 / 8,11 / 9,00 |
| `HB03A` | 5,42 / 4,51 / 9,92 / 11,17 | 8,14 / 7,78 / 14,43 / 16,40 |
| `HS08A` | 4,47 / 3,78 / 7,67 / 8,63 | 6,39 / 6,56 / 8,88 / 9,94 |
| `HC00A` | 6,32 / 6,80 / 10,01 / 10,74 | 10,19 / 8,04 / 18,76 / 33,07 |

**Título, menu principal e parque, com placa** (rota de `ib17_smooth`; mediana / 95% / 99%)

| Trecho | Imagens por segundo | Desligada | Ligada |
|---|---|---|---|
| Título e menu principal, 640x480 | 30 → 60 | 2,88 / 5,15 / 6,96 | 2,59 / 4,69 / 6,44 |
| O mesmo, 2x e 4 amostras | 30 → 60 | 3,42 / 5,38 / 6,61 | 2,98 / 4,94 / 6,39 |
| Parque | 60 → 60; a cena de história nele, 30 → 60 | 4,12 / 7,30 / 8,18 | 3,85 / 6,22 / 8,00 |

A imagem do meio custa 0,86 ms de trabalho em 640x480 e 1,38 ms em 2x. No jogo de verdade, com a janela de 1707x960, o
título deu 30,0 imagens do jogo mais 30,0 do meio por segundo, com 3,0 ms por campo (2,6 sem a opção) e velocidade certa. Com o VSync ligado o resultado foi o mesmo.

**Onde não chega a 60, e por quê**

- **Imagem parada ou preta** (carga, transição, fim de cena): não há movimento para mostrar. A imagem do meio é feita, mas
  sai igual.
- **Primeiro segundo e cortes de câmera:** 54 a 58 imagens. No corte falta uma imagem, porque misturar dois lugares seria defeito.
- **`HC00A`:** um segundo com 48, onde o próprio jogo caiu para 24.
- **`HT11A`:** dois segundos com 51 e 26, com a câmera parada e só um detalhe pequeno mudando.
- **`HC00A` por software:** um segundo com campos acima de 16,7 ms.

**Defeitos visuais procurados:** imagem duplicada, tremor, peça fora do lugar, corte misturado, texto e menu borrados.
Foram examinadas por comparação automática 1.858 imagens do meio na Original, 1.136 na Remastered e 590 no título e no menu.
As piores de cada cena foram olhadas uma a uma: são movimentos rápidos no meio do caminho certo. Nenhum defeito conhecido
sobrou nas cenas vistas. Limite conhecido: uma peça que gira muito rápido fica um pouco menor no meio do giro.

### 5. Comparação com a referência

- **Opção desligada:** comparada com a 0.15.3 (`fd4ebd0`) em jogo novo, fases 0 e 4, `HB03A`, `HS08A` e `HC00A`, na
  Original com placa, na Original por software e na Remastered com placa. As 3.141 imagens e os 18 estados finais são
  iguais. As referências da IB15 também passam.
- **Opção ligada:** `ib17_smooth` compara, campo a campo, o jogo, o som, a memória de vídeo e o cartão de memória. Também
  repete com a opção uma sessão gravada sem ela, e liga e desliga a opção no meio do jogo. Tudo igual.
- Não houve comparação com o Blue Stinger.

### 6. Riscos e limitações

- Não medidos: PC fraco de verdade, placa integrada, monitor real de 60 Hz (o do teste é de 75 Hz) e
  FreeSync/G-Sync. Em 75 Hz, 60 imagens não caem todas no mesmo intervalo, com ou sem a opção. O PC lento foi imitado
  com menos processadores.
- Não vistos: chefes, as outras casas e cenas de história, mapa, monitor de horror e mensagens.
- As cenas foram abertas pela memória, com botões sorteados, e não jogadas do começo ao fim.
- Ninguém jogou uma partida longa com a opção; pode haver defeitos que a comparação não acusou.
- A revisão independente pelo Codex não rodou: limite de uso até 29/12/2026, 8h.

### 7. Dados privados não versionados

Nenhum dado do jogo foi versionado. Imagens, medições e a instalação de teste ficam em `tmp/r176`.

### 8. Critérios de saída

- [x] Opção no menu das duas edições, ligada na Remastered e desligada na Original.
- [x] 60 imagens diferentes por segundo nas cenas medidas que o jogo desenha a 30, fora as exceções listadas.
- [x] Desligada: igual à 0.15.3.
- [x] Ligada: mesmo jogo, som, saves, filme e gravação de sessão.
- [x] PC que não acompanha: o jogo não fica mais lento por causa da opção.
- [x] Testes novos, com casos que falham no código anterior.
- [ ] PC fraco e placa integrada de verdade (IB17.9).
- [ ] Chefes e as outras casas, na partida gravada da IB16.

### 9. Próximos passos

IB17.7: câmera com o analógico direito e controles modernos, começando pelo estudo.
