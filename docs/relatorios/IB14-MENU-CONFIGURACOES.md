# Configurações dentro do jogo, versão 0.14.6

## Pedido

Um jogador pediu um menu de configurações como o dos jogos de PC em todos os jogos: vídeo, controles e "Sair para a
área de trabalho" (BlueStingerRecomp, issue 12). O Illbleed já tinha um menu na 0.14.5, mas nada na tela avisava isso, e
faltavam opções. Nenhum código do projeto citado pelo jogador foi copiado.

## O que existe agora

| Item do pedido | 0.14.5 | 0.14.6 |
|---|---|---|
| Abrir o menu | Esc, F1 ou Back do controle | também F10; um aviso de 6 segundos no início mostra as teclas |
| Tela cheia, sem bordas, janela | sim | igual; Alt+Enter agora fica salvo |
| Resolução | interna, 1x a 4x | também o tamanho da janela, de 640x480 a 1920x1440, limitado ao monitor |
| Proporção | só 4:3 | 4:3 ou preencher (estica a imagem) |
| VSync | sim | igual |
| Teclas e botões | sim | também A/B e X/Y trocados e zona morta do analógico |
| Sair para a área de trabalho | "Sair do jogo", sem confirmar | com confirmação; a resposta inicial é "Não" |

- O menu também é percorrido pelo analógico do controle.
- Opção sem efeito não muda e diz o motivo: "só com Vulkan" ou "só em janela".
- O botão que fecha o menu não chega ao jogo: ele só volta a valer depois de solto.
- O RecompLauncher recebeu tamanho da janela, proporção e zona morta. Os outros itens já estavam lá.
- Um `configuracoes.toml` da 0.14.5 continua valendo, com o mesmo comportamento de antes.

## O que ficou de fora

| Item | Motivo |
|---|---|
| Limite de FPS | O jogo anda no próprio ritmo de 59,94 campos por segundo. Um limite menor deixaria o jogo lento; um maior não mudaria nada |
| Sensibilidade do mouse | O jogo não usa mouse |
| 16:9 de verdade | A cena é montada em 4:3. "Preencher" estica a imagem e o texto do menu diz isso |

## Testes

- `ctest` completo com o disco: 59 de 59. O teste novo é `game_settings`: arquivo, limites, área da imagem, botões
  trocados, entradas presas e páginas do menu. 17 defeitos colocados de propósito em cópias foram todos detectados.
- Perfil do RecompLauncher: 0 erros no esquema da Recomp Store.
- No jogo, com Vulkan: aviso inicial, F10, janela de 640x480 para 1280x960 na hora, preencher, tela cheia, sem bordas, volta para
  a janela, Alt+Enter salvo, botões trocados, zona morta, restaurar padrões e sair com confirmação (código 0).
- No jogo, com `--gdi --software`: proporção com barras e opções marcadas como "só com Vulkan".
- **Desempenho:** duas rodadas alternadas de cada versão na abertura, com cerca de 620 quadros cada, no mesmo PC.
  Trabalho médio por quadro: 3,70 e 3,45 ms na 0.14.5; 3,63 e 3,65 ms na 0.14.6. Ritmo da 0.14.6: 60,00 quadros por
  segundo, sem falta de som. A diferença entre as versões é menor que a diferença entre rodadas da mesma versão.

## Não verificado

- Controle físico no menu: analógico e botão que fecha o menu só foram conferidos no código e no teste de unidade.
- Outros PCs, dois monitores e escala do Windows diferente da usada no teste.
- As opções novas dentro do RecompLauncher: só o esquema do perfil foi conferido.
- Desempenho na parte jogável: a comparação foi feita na abertura.
