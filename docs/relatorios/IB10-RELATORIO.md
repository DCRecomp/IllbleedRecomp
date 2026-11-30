# IB10 — Controles (SDL3)

**Resultado: concluída em 29/11/2026.** O jogo recebe o controle do Dreamcast a partir do teclado e
de controles SDL3, por ligações remapeáveis, com zona morta radial no analógico e limiar nos
gatilhos. Conectar, desconectar e reconectar um controle durante o jogo funciona.

## Implementação

- **`native/include/ib/input_map.hpp` (`ib_native_controls`):** 15 ações (Start, A, B, X, Y,
  quatro direções do direcional, quatro do analógico e os dois gatilhos). Cada ação aceita várias
  entradas: `key:<tecla>`, `button:<botão no layout padrão do SDL>` e `axis:<eixo>[+|-]`.
  `InputMap::map` converte um instantâneo de entrada em `port::PadState`:
  - zona morta radial de 24% no analógico, com reescala até o extremo;
  - limiar de 12% nos gatilhos;
  - tecla ou botão ligado a uma direção do analógico produz deflexão total.
- **`native/include/ib/sdl_gamepads.hpp` (`ib_native_sdl`):** abre os controles que o SDL3
  reporta e segue os eventos de conexão. O controle ativo é o último conectado. Quando ele sai, o
  anterior assume. Entradas de controle são ignoradas sem controle conectado.
- **SDL3 3.2.30**, licença zlib, incorporado em `third_party/SDL3` e compilado estático
  (`IB_ENABLE_SDL3`).
- **`Illbleed.exe`** combina as teclas da janela e o controle ativo. As ligações ficam em
  `controles.txt`, criado com os padrões quando não existe. Um arquivo inválido mostra o erro e
  mantém os padrões.

Padrões:

| Ação | Teclado | Controle |
|---|---|---|
| Start | Enter | Start |
| A / B / X / Y | Z / X / A / S | Sul / Leste / Oeste / Norte |
| Direcional | I / K / J / L | Direcional |
| Analógico | Setas | Analógico esquerdo |
| Gatilhos L / R | Q / E | Gatilhos |

## Testes (`native_controls`)

| Grupo | Casos |
|---|---|
| Matriz | Cada uma das 15 ações pelo teclado e pelo controle, e as mesmas entradas de controle ignoradas sem controle conectado |
| Zonas mortas | 20% dentro da zona, 62% reescalado, diagonal radial de 0,18 por eixo, gatilho abaixo do limiar e no fim do curso, zona configurável |
| Remapeamento | Start na barra de espaço e no Back, A no botão leste, analógico no eixo direito, ida e volta pelo texto, ação desconhecida e entrada desconhecida recusadas sem perder as ligações |
| SDL3 | Controle virtual conectado, botão e eixo chegando ao `PadState`, desconexão soltando as entradas, reconexão com outro botão e registro de quatro eventos |

O teste da janela do jogo instalado chegou ao título com Enter pelo novo caminho e criou
`controles.txt`.

## Limitações

- Um jogador só, na porta A. Vários controles não ocupam portas diferentes.
- Sem vibração (Puru Puru Pack). Sem interface de remapeamento: o remapeamento é feito pelo
  arquivo.
- O teste de reconexão usa o controle virtual do SDL3. Nenhum controle físico foi testado nesta
  máquina.
