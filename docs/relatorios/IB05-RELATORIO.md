# IB05 — Boot híbrido e primeiro quadro

**Resultado: concluída em 29/11/2026.** O C++ gerado na IB04 executou a edição USA desde a
entrada `0xAC010000` até o primeiro quadro desenhado pelo jogo. O quadro coincidiu com a
captura do Flycast dentro das tolerâncias abaixo. A sequência de configuração de hardware até
o primeiro render também coincidiu.

O primeiro quadro é a tela de aviso de cartão de memória ("No Memory Card with 7 blocks
free…"), no início do fade-in. A configuração de referência tem um controle na porta A e
nenhum cartão de memória.

## O que roda e o que é modelado

O código do jogo roda no C++ gerado (`ib_game_image`). O host de validação
`tests/integration/us_first_frame.cpp` fornece o hardware por provedores legados em `legacy/`,
compilados na biblioteca `ib_legacy_boot`:

| Provedor | Conteúdo |
|---|---|
| `legacy/boot/boot_bus.*` | RAM, VRAM, TMU, INTC, Holly. Inclui DMA de canal 2 para o TA e para texturas, DMA G2/AICA, Maple com controle padrão na porta A e demais portas vazias, RTC, identificação do modem e área de expansão vazia. |
| `legacy/pvr/pvr_ta.*` | Decodificador da FIFO do TA. Cobre polígonos de todos os tipos de vértice, sprites e fim de lista com interrupções. Volumes modificadores são lidos e contados, mas não desenhados. |
| `legacy/pvr/pvr_render.*` | Rasterizador de software do ISP/TSP, com plano de fundo, listas opaca, punch-through e translúcida, texturas e paletas. Também grava o framebuffer em `FB_W_CTRL` e o lê como o Flycast lê. |
| `legacy/aica/arm7.*` | Interpretador ARM7 (ARMv4, estado ARM) para o driver de som do jogo, com FIQ. |
| `legacy/aica/aica.*` | Registradores da AICA, três temporizadores, interrupções para o ARM e para o SH-4 e estado de key-on dos canais. Não sintetiza som nem executa o DSP. |
| `legacy/firmware/boot_firmware.*` | Chamadas de firmware: GD-ROM sobre as faixas locais, flash e `SYSINFO`. |

O jogo copia rotinas de interrupção para a RAM, abaixo da imagem compilada. Esse código roda no
interpretador SH-4 da IB03. No primeiro quadro foram **29.532 instruções interpretadas em 23
endereços**. Uma interrupção nunca entra entre um desvio interpretado e seu delay slot.

## Referência

- O Flycast, compilado a partir de `C:/Source/flycast-oracle`, rodou com interpretador, BIOS
  HLE e `rend.EmulateFramebuffer = yes`. O observador `tmp/ib05-reference/observer.inc` grava o
  estado na entrada (`start.regs`, `.ram` e `.pvr`), cada acesso de hardware (`events.bin`) e
  os quadros.
- **Primeiro quadro desenhado:** o primeiro quadro visível e com conteúdo depois de o jogo
  apagar a saída, no vblank 181 da referência. A mesma regra é aplicada no host nativo.
- **Quadro posterior:** 180 campos depois do primeiro, com o fade-in já concluído.

## Resultado medido

Os valores abaixo vêm de `us_first_frame/summary.txt`, no build Release.

| Medida | Nativo | Flycast |
|---|---|---|
| Campo do primeiro quadro | 151 | 181 |
| Renders até o quadro posterior | 188 | — |
| Escritas de configuração antes do primeiro render | 358 | 358, idênticas em ordem e valor |
| Bytes de comandos de som (G2 canal 0) antes do primeiro render | 1.826.688 | 1.826.688 |
| Primeiro quadro: diferença máxima por canal | 8 | — |
| Quadro posterior: diferença máxima por canal | 8 | — |
| Quadro posterior: pixels acesos | 6.894 | 7.023 |
| Quadro posterior: caixa dos pixels acesos | x 92–539, y 187–300 | igual |
| Instruções ARM executadas | 45.015.543, nenhuma indefinida | — |

## Tolerâncias documentadas

1. **Sequência de inicialização.** As escritas em registradores de Holly, PVR e AICA, até a
   primeira escrita em `STARTRENDER`, devem ser iguais em ordem, endereço e valor. Ficam fora
   desta comparação:
   - os reconhecimentos de interrupção (`0x005F6900` e `0x005F6908`);
   - o disparo do Maple por campo (`0x005F6C04` e `0x005F6C18`);
   - os registradores de suspensão do G2, alternados pelo polling do driver de som;
   - as escritas do canal 0 do G2 (`0x005F7800`–`0x005F781F`).

   Para o canal 0, o total de bytes transferidos deve ser igual. O agrupamento dessas
   transferências depende do tempo entre o ARM e o SH-4. Na referência, um envio de 0x60 bytes
   saiu em duas transferências, de 0x40 e de 0x20 bytes. No nativo, saiu numa transferência só.
2. **Quadros.** Os dois quadros devem ter o mesmo tamanho (640×478). Nenhum canal de nenhum
   pixel pode diferir em mais de 8, um passo do framebuffer RGB555. No quadro posterior, a caixa
   dos pixels acesos deve ser idêntica, e a contagem de pixels acesos não pode diferir em mais de
   5%. A referência rasteriza na GPU e o modelo, em software. A diferença de um passo vem do
   arredondamento e do filtro bilinear nas bordas das letras. No início do fade-in, quase todo
   valor fica no limiar entre 0 e 8. Por isso, o primeiro quadro tem 3.029 pixels acesos contra
   1.908 da referência, sem diferença acima de 8.

Duas mutações comprovaram que o teste rejeita falhas. Com um pixel preto da referência alterado
para 16, o resultado foi `later=FAIL`. Com o valor de uma escrita em `FB_W_CTRL` alterado no log
de eventos, o resultado foi `sequence=FAIL`.

## Limitações

- **Tempo.** O C++ gerado não informa quantas instruções executa. O host avança 20 ciclos por
  bloco e por instrução interpretada. Por isso, o nativo chega ao primeiro quadro no campo 151,
  e a referência, no 181. A RAM no instante do quadro não é comparada.
- **Código interpretado.** As rotinas copiadas para a RAM ainda rodam no interpretador. A
  tradução desses trechos fica para a IB06 em diante.
- **Áudio.** A AICA não gera som. O monitor de canal informa o envelope como 0 para canais com
  key-on e como silêncio para os demais. A DMA interna da AICA só sinaliza o fim.
- **Vídeo.** O renderizador não cobre volumes modificadores, a tabela de fog nem o formato
  bump-map. Ele conta esses casos em `renders.tsv`, e nenhum apareceu até o quadro posterior. A
  lista translúcida é ordenada por strip quando a ordenação automática está ativa. A gravação no
  framebuffer segue o Flycast e ignora o entrelaçamento do `SCALER_CTL`.
- **Entrada e cartão.** A comparação cobre só a configuração da referência, com controle sem
  botões pressionados e sem cartão de memória.

## Reprodução

Os dados privados ficam em `tmp/ib05-first-frame/`: entrada, quadros, `events.bin` e
`flash.bin`. As faixas ficam em `tmp/ib02-gdi/`. O Git ignora as duas pastas.

```powershell
cmake -S . -B tmp/ib04-us-entry/build `
  -DIB_US_FIRST_FRAME_REFERENCE:PATH=C:/Source/recomp-illbleed/tmp/ib05-first-frame `
  -DIB_US_GDI:FILEPATH=C:/Source/recomp-illbleed/tmp/ib02-gdi/illbleed.gdi `
  -DIB_US_FLASH:FILEPATH=C:/Source/recomp-illbleed/tmp/ib05-first-frame/flash.bin
cmake --build tmp/ib04-us-entry/build --config Release --parallel 6
ctest --test-dir tmp/ib04-us-entry/build -C Release -R "^us_first_frame$" --no-tests=error --output-on-failure
ctest --test-dir tmp/ib04-us-entry/build -C Release --output-on-failure
```

Com os dados privados, os 37 testes passaram. Numa árvore limpa, sem dados do jogo, passaram os
23 testes. Entre eles está `legacy_devices`, que testa com dados sintéticos o ARM7, a AICA, o TA,
o rasterizador, a leitura do framebuffer, o Maple e o DMA G2.
