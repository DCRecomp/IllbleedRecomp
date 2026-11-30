# IB12 — Vídeo e filmes

**Resultado: concluída em 29/11/2026.** O filme Sofdec do disco é decodificado por código nativo e
reproduzido pelo relógio do áudio. A validação cobre a sincronia de imagem e som, a proporção da
tela, o término e a interrupção, e compara a decodificação com um decodificador independente.

## O filme

A árvore do disco tem um único filme Sofdec, `AMAZON/SFD000.SFD` (3,4 MB). É um MPEG program
stream com vídeo MPEG-1 de 320×240 a 30 fps no stream `0xE0` e áudio CRI ADX estéreo de
44,1 kHz no stream `0xC0`, com 352.797 amostras. A introdução e as outras cenas vistas no roteiro
são renderizadas em tempo real pelo jogo.

## Implementação (`native/include/ib/movie.hpp`, `ib_native_movie`)

- **Demux e vídeo:** pl_mpeg (MIT, `third_party/pl_mpeg`) separa os streams e decodifica o
  MPEG-1. Dois problemas de fim de fluxo foram corrigidos sem alterar a biblioteca:
  - Num buffer em memória, o descarte de bytes já lidos impedia o pl_mpeg de ver o fim dos
    dados. Um callback de carga passa a marcar o fim, e a última imagem é decodificada.
  - Quando o fluxo termina numa imagem B, o pl_mpeg não devolvia a referência retida. Ela agora
    é entregue no fim.

  O decodificador recebe uma cópia própria dos dados, porque o descarte move os bytes no buffer.
- **ADX:** decodificador próprio para o tipo 3 (4 bits, blocos de 18 bytes, versões 3 e 4), com
  coeficientes de predição calculados a partir da frequência de corte e marcador de fim.
- **`MoviePlayer`:** escolhe o quadro mais novo já devido na posição do áudio (`videoFrameAt`). A
  reprodução termina quando o áudio acaba e o último quadro já foi devido, ou na interrupção.
- **`fitAspect`:** maior retângulo 4:3 centralizado na janela, com barras laterais ou em cima e
  embaixo.

## Evidência

`us_movie` comparou com o ffmpeg (quadros RGBA e PCM 16 bits gerados localmente em
`tmp/ib12-movie/`):

| Item | Resultado |
|---|---|
| Quadros | 239, igual à referência |
| Imagem | todos os quadros acima de 30 dB (pior 35,3 dB, média 54,0 dB; a diferença vem da conversão YUV→RGB) |
| Tempo dos quadros | um período de quadro (33,3 ms) entre quadros consecutivos |
| Áudio | 705.594 amostras idênticas às do ffmpeg |
| Sincronia | vídeo 7,967 s e áudio 8,000 s, com diferença menor que um quadro |
| Reprodução a 60 Hz pelo relógio do áudio | quadro sempre correto para a posição, nenhum quadro pulado, fim quando o áudio acaba |
| Interrupção aos 3 s | fim imediato e nenhum quadro depois |
| Proporção | janela 4:3 preenchida; 16:9 com barras laterais (960×720 em x = 160); quadrada com barras em cima e embaixo |

`native_movie` (sintético) cobre o cabeçalho ADX, a primeira amostra, a recusa de codificação não
suportada, a escolha do quadro, o término esperando o último quadro, a interrupção e a proporção
em 1920×1080.

## Limitações

- No build híbrido, o jogo ainda reproduz o filme com o próprio decodificador, pelo conversor YUV
  do TA (IB06). Ligar o reprodutor nativo à chamada de filme do jogo exige identificar essa rotina
  no código recompilado. Isso fica para a substituição dos provedores legados.
- O áudio do filme ainda não sai pelo dispositivo de som (IB14).
