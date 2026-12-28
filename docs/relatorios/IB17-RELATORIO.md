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
| IB17.6 60 imagens por segundo nas duas edições | pendente |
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
