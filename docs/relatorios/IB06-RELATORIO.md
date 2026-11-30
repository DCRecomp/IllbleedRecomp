# IB06 — Primeira fatia jogável e Builder inicial

**Resultado: concluída em 29/11/2026.** Um roteiro de entrada leva o C++ recompilado da tela de
aviso até o parque, a primeira área controlável. Ali, o personagem anda e o menu de status abre.
Os quadros nos pontos de controle coincidem com o Flycast dentro das tolerâncias abaixo. O
Builder instala o jogo a partir do CHD do usuário e verifica a instalação.

## Roteiro de entrada

O roteiro fica em `config/ib06_route_us.txt` e não contém dados do jogo. Os botões são indexados
pela leitura de condição do controle, e não pelo tempo do emulador. Assim o jogo recebe a mesma
entrada nas duas execuções, embora o tempo nativo seja aproximado.

| Leitura | Ação |
|---|---|
| 120 a 1170, a cada 150 | Start por 4 leituras: aviso, título, New Game e pular a introdução |
| 1500 | Captura no parque, parado |
| 1600 a 1720 | Analógico para frente |
| 1730 e 1900 | Capturas depois de andar |
| 1950 | Start, que abre o menu de status |
| 2050 | Captura do menu de status (render em textura) |

O Flycast de referência (`tmp/ib06-reference/`) recebe o mesmo roteiro por um gancho na leitura do
controle. As capturas privadas ficam em `tmp/ib06-route/`.

| Captura | PSNR | Pixels com canal >32 | Contra a captura 1500 |
|---|---|---|---|
| 1500 | 28,6 dB | 1,9% | — |
| 1730 | 25,5 dB | 3,8% | 17,4 dB |
| 1900 | 25,6 dB | 3,6% | 17,4 dB |
| 2050 | 30,5 dB | 1,0% | 14,2 dB |

**Tolerâncias.** Cada captura precisa ter PSNR de pelo menos 24 dB, e no máximo 5% dos pixels
podem ter um canal mais de 32 níveis distante da referência. Depois de andar, cada captura precisa
ficar pelo menos 3 dB mais perto da própria referência do que da captura feita antes de andar.
Com o roteiro sem o analógico, as capturas 1730 e 1900 falharam com `NOT_MOVED`.

## Boot a partir do disco

`legacy/firmware/disc_boot.*` monta o estado em que o firmware HLE deixa o console antes do
bootstrap do IP.BIN, em `0xAC008300`:
- área de sistema, vetores e ganchos do firmware;
- IP.BIN e `1ST_READ.BIN`, lidos do ISO 9660 da faixa de alta densidade;
- informações do sistema e o checksum da área de sistema;
- registradores da AICA e do SH-4.

O bootstrap roda no interpretador até `0xAC010000`. O teste `us_disc_entry` comparou esse ponto
com a captura do Flycast: **16 MiB de RAM, 59 campos de registradores e o bloco de registradores
do PVR iguais**. A exceção documentada são os 4 bytes do relógio gravado na flash ao ligar
(`0x8C000078`–`0x8C00007B`).

Para isso, entraram:
- a RAM no cache de operandos;
- os registradores restantes do CCN;
- as chamadas `SYS_MISC` e os comandos de GD-ROM REQ_MODE, SET_MODE, PAUSE, RELEASE, SEEK, STOP e REQ_STAT;
- os valores de reset do Holly;
- o comportamento de `SOFTRESET`.

Sem flash do usuário, o jogo cria uma flash padrão: região EUA, inglês, NTSC e configuração do
sistema com o relógio do host.

## Renderizador

A IB06 acrescentou ao renderizador:
- névoa por tabela e por vértice;
- mipmaps com seleção de nível e filtro trilinear, como o amostrador da referência;
- o conversor YUV do TA;
- render em textura pelo caminho de 64 bits.

A cópia dos registradores por render, as tabelas de entrelaçamento e as faixas de linhas em
paralelo reduziram o tempo de render de 75 s para 10 s no roteiro, sem mudar o resultado. O
roteiro inteiro (32,8 s de jogo) roda em 25,7 s.

## Executável e Builder

- **`Illbleed.exe`** (`app/illbleed_main.cpp`) parte do disco instalado em `disc\` e mostra o
  framebuffer numa janela a 59,94 campos por segundo. A flash fica salva em `save\flash.bin`.
  Teclado: Enter = Start, Z = A, X = B, A = X, S = Y, setas = analógico, I/J/K/L = direcional,
  Esc = sair. Com `--verify`, roda sem janela até o primeiro quadro desenhado.
- **`Illbleed-Recompiler.exe`** (interface) e **`ib-builder.exe`** (linha de comando) usam o
  mesmo núcleo (`builder/builder_core.*`):
  1. validação;
  2. Visual Studio pelo vswhere;
  3. faixas do disco, com o GDI copiado e o CHD extraído pelo chdman;
  4. identidade do `1ST_READ.BIN` por tamanho e SHA-256;
  5. tradução pelo `ib-recomp`;
  6. CMake com Ninja e CRT estático;
  7. compilação;
  8. pacote;
  9. `--verify`;
  10. troca da instalação, preservando `save\`.

  A falha de qualquer etapa mantém a instalação anterior.

Ensaios:
- O Builder de `dist/Illbleed-Recompiler` instalou a partir de `ISO/Illbleed (USA).chd`, e a
  verificação chegou ao primeiro quadro no campo 306.
- A janela do jogo instalado mostrou a tela de aviso. Com Enter, foi ao título e depois ao jogo.
- O teste `builder_install` repete a instalação a partir do CHD.

## Testes

Com os dados privados, os 40 testes Release passaram. Os testes privados novos são
`us_input_route`, `us_disc_entry` e `builder_install`. O teste sintético `legacy_devices` ganhou
casos de flash padrão e CRC, conversor YUV, render em textura e névoa.

## Limitações

- **Ritmo:** o tempo continua aproximado por bloco. O ritmo é próximo do tempo real, mas cenas
  pesadas podem ficar abaixo de 60 campos por segundo.
- **Áudio:** não há saída de som. A AICA não sintetiza (IB14).
- **Controles:** só teclado, sem gatilhos nem controle físico (IB10).
- **Cartão de memória:** não há VMU, e o jogo avisa que não vai salvar (IB11).
- **Vídeo:** os volumes modificadores (sombras) ainda não são desenhados.
- **Entrada do disco:** o Builder aceita GDI e CHD. CDI, CUE e arquivos compactados ainda não
  passam pelo Builder.
- **Compilador:** é preciso ter o Visual Studio com C++. O compilador portátil do Blue Stinger
  não foi portado.

## Reprodução

```powershell
cmake -S . -B tmp/ib04-us-entry/build `
  -DIB_US_ROUTE_REFERENCE:PATH=C:/Source/recomp-illbleed/tmp/ib06-route `
  -DIB_US_DISC_IMAGE:FILEPATH="C:/Source/recomp-illbleed/ISO/Illbleed (USA).chd" `
  -DIB_CHDMAN:FILEPATH=C:/Source/recomp-illbleed/tmp/mame-verify/chdman.exe
cmake --build tmp/ib04-us-entry/build --config Release --parallel 6
ctest --test-dir tmp/ib04-us-entry/build -C Release --output-on-failure
```
