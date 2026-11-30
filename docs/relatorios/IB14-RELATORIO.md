# IB14 — Áudio

**Resultado: concluída em 29/11/2026.** O som do jogo agora é gerado pelas 64 vozes do AICA e
sai pelo SDL3 no `Illbleed.exe`. Os testes validam eventos de início e fim, níveis, mixagem,
loops, altura, ADPCM, filtro e o relógio de amostras. No roteiro da IB06, a comparação com o
Flycast mostra a mesma sequência de notas, a mesma intensidade e o mesmo ritmo.

## Síntese (`legacy/aica/aica_voice.*`)

Cada voz:
- lê PCM de 16 bits, PCM de 8 bits ou ADPCM Yamaha de 4 bits da RAM de som, além do ruído
  (SSCTL);
- avança na altura dada por OCT/FNS, com interpolação linear entre amostras;
- faz loop entre LSA e LEA. No ADPCM, o preditor volta ao estado do início do loop, e o
  formato contínuo compara a posição em blocos de 4 amostras;
- tem envelope de amplitude (ataque exponencial, dois decaimentos lineares, liberação), com
  escala por tecla (KRS) e LPSLNK. Os tempos por taxa vêm da especificação do chip;
- passa por um filtro passa-baixa com envelope próprio (FLV0 a FLV4) e ressonância Q. O roteiro
  usa o filtro em 223 das 228 notas. O filtro é um biquad padrão com modelo próprio dos registradores:
  corte em oitavas (512 passos por oitava, 0x1FFF aberto) e ressonância com Q 4 plano;
- tem atenuação por TL, DISDL e DIPAN em passos de 0,375 dB.

A mistura (`legacy/aica/aica.cpp`):
- soma as vozes e aplica o volume mestre (MVOL), o modo mono e a saída de 18 bits;
- satura uma única vez, depois da soma;
- produz um quadro estéreo a cada 4535 ciclos do SH-4 (44,1 kHz), entregue em blocos de 512
  quadros pela nova fronteira `port::AudioSink`;
- atualiza os monitores do canal: a leitura de 0x2810 dá o loop, a fase e o nível, e a de
  0x2814 dá a posição. Antes, esses monitores tinham valores fixos.

Os eventos de voz (início, fim, loop, liberação) ficam disponíveis para validação.

## Saída nativa (`native/sdl_audio.*`, `ib_native_sdl`)

- `SdlAudio` toca no dispositivo padrão em 44,1 kHz estéreo, com fila entre 40 ms e 160 ms.
- O jogo roda no relógio do vídeo. Um bloco que passaria do limite é descartado. Uma fila
  vazia recebe de novo 40 ms de silêncio.
- No `Illbleed.exe`, o som é ligado quando há dispositivo. `--mute` toca silêncio.
- `Illbleed.exe --verify`, usado pelo Builder, agora exige o primeiro quadro desenhado e o
  primeiro som. O jogo fica em silêncio até o primeiro Start, então a verificação aperta Start
  uma vez. Resultado: quadro no campo 306, som no campo 962.

## Evidência

| Ensaio | Resultado |
|---|---|
| `audio_synthesis` (sintético) | início no campo de escrita e fim exato no LEA; níveis de TL, DISDL, pan e MVOL (−6 e −12 dB); soma de vozes e saturação após a soma; 9 loops em 1000 amostras e releitura de LSA..LEA; monitor com loop, fase e posição; liberação da taxa 62 em 150 a 170 amostras; altura (oitava acima e abaixo, FNS 512 = 1,5×); ADPCM igual ao decodificador de referência, inclusive no loop; ataque de cerca de 12 ms; nível de decaimento; filtro aberto, corte, ganho 1 em DC e envelope do filtro |
| `native_audio_out` | 27.648 quadros tocados no ritmo real, sem esvaziar a fila; uma rajada acima do limite descartada |
| `us_audio_route` (roteiro da IB06) | 228 notas em 30 canais, até 25 vozes simultâneas; 66% dos quadros com som; −15,5 dBFS; 0,14% de amostras saturadas; nenhuma lacuna no fluxo |
| Relógio de amostras | erro menor que 1 amostra contra o relógio do SH-4 (4535 ciclos por amostra); 735,2 amostras por campo, contra 735,7 esperadas a 59,94 Hz (0,07%) |

### Comparação com o Flycast

O Flycast instrumentado (`tmp/ib14-reference`, com o DSP desligado, como é o padrão dele)
gravou a saída mixada e o início de cada nota no mesmo roteiro.

| Medida | Nativo × Flycast |
|---|---|
| Notas | 228 × 238. 198 aparecem na mesma ordem de canais (83%) |
| Intervalo entre notas seguidas | erro mediano de 10 amostras (0,23 ms). 72% dentro de 1 ms e 80% dentro de um campo |
| Nível nos 100 ms após cada nota | diferença mediana de +0,1 dB; 80% dos casos entre −1,3 e +1,6 dB |
| Nível geral desde a primeira nota | −15,0 × −15,2 dBFS |
| Amostras saturadas | 4.216 × 3.336 |
| Trechos longos alinhados | −10,2 × −10,2, −24,2 × −23,2 e −11,1 × −11,3 dBFS |
| Forma de onda nos 50 ms após cada nota | correlação mediana de 0,87 |

As maiores diferenças de tempo vêm de trechos em que o jogo espera o carregamento do disco. A
duração dessa espera muda entre os dois sistemas e desloca as notas seguintes.

## Independência do Flycast (revisão de 30/11/2026)

O `LEGAL.md` proíbe copiar ou adaptar código do Flycast (GPL-2.0). Nenhum código foi copiado. Mas a primeira
versão desta etapa seguia três modelos que o Flycast deduziu do chip:
- a fórmula de coeficientes e a tabela de ressonância do filtro;
- o nível de início do ataque (0x280);
- a escala do monitor de envelope.

Antes de publicar, os três foram trocados por modelos próprios:
- o filtro biquad descrito acima;
- o ataque começando do silêncio (0x3FF);
- o monitor que mostra o nível de uma voz tocando e todos os bits ligados numa voz parada.

A escala por tecla do envelope foi reescrita. Os números da comparação acima já são do modelo próprio.

O que continua vem de documentação pública da Yamaha ou é lógica genérica:
- as tabelas de tempo do envelope e o ADPCM Yamaha;
- a altura (OCT/FNS);
- os passos de 0,375 dB e 3 dB.

O Flycast segue só como oráculo externo de comparação.

## Limitações

- O DSP de efeitos (reverberação) não é modelado. Um canal enviado só ao efeito toca seco,
  24 dB abaixo do nível de envio. No roteiro, nenhuma nota usou só o efeito.
- Os LFOs de altura e de amplitude não são modelados. O roteiro não os usa.
- A entrada de áudio do CD (CDDA) não é misturada.
- A síntese ainda está no modelo legado do AICA. A IB15 a separa do produto junto com o restante
  do legado.
