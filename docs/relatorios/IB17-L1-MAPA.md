# IB17-L1: mapa dos textos

Este relatório registra contagens, formatos, endereços e limites. Nenhum texto, transcrição, tradução, imagem ou áudio do
jogo é incluído. Tudo vem de uma cópia local fornecida pelo usuário e da leitura do executável americano
(`1ST_READ.BIN`, base `0x8C010000`). Os endereços abaixo são desse executável.

"Provado" aqui quer dizer lido no código do jogo ou contado nos arquivos. O jogo não foi executado nesta etapa.

## Resumo

| Fonte | Quantidade que o jogo americano usa | Troca por arquivo |
|---|---:|---|
| Mensagens de tela `ME_*.MEB` e `MC_WMES.MEB` | 483 em 16 arquivos, mais 6 em 1 | Sim, menos 9 (ver `INDA1` e `INDA2`) |
| Legendas de cena, bloco inglês dos `.EVE` | 1.600 posições em 215 arquivos; 57 com texto | Sim |
| Créditos `STAFF_FE.DAT` e `STAFF_TE.DAT` | 75 nomes e 48 cargos em cada | Sim |
| Texturas com palavras de tela, menu ou narração | 132 imagens em 56 arquivos | Sim, com imagem nova |
| Texturas com letras no cenário | 729 imagens | Sim, com imagem nova; opcional |
| Palavras dentro do executável | 11 do minijogo, 4 avisos da câmera e 4 rótulos do save | Não; exige código |
| Voz | uma trilha só, em inglês | Não nesta frente; legenda na L5 |
| Filme `.SFD` | 1, sem legenda e sem texto a traduzir | Não precisa |

## Mensagens `.MEB`

A variável de idioma fica em `0x8C1A4E96`: 0 é japonês, diferente de 0 é inglês. `0x8C05E300` grava nela o valor montado em
`0x8C02E308` com a constante 1. O executável americano roda, portanto, sempre em inglês.

A tabela de telas em `0x8C0A9DF0` (registros de `0x44` bytes) liga cada `FORM*.SPC` ao seu `.MEB`. O carregador `0x8C02E540`
abre os dois e troca a segunda letra do nome por `J` ou `E` conforme o idioma. Isso prova a função dos grupos:

- `ME_`: inglês, lido pelo jogo americano.
- `MJ_`: japonês, presente no disco e não lido pelo jogo americano.
- `MC_`: comum aos dois idiomas, aberto por nome fixo. Tem 3 mensagens em japonês e 3 em inglês.

| Arquivo | Mensagens `ME_` | Tela | Prova: quem abre ou usa |
|---|---:|---|---|
| `HREG` | 185 (100 + 85) | Seção 0: nomes e trechos inseridos em outras mensagens. Seção 1: avisos durante o jogo | `0x8C01F27E`, tabela `0x8C0A8E34` |
| `IMES` | 100 | Itens, `FORM006` | tela 12, `0x8C02560C` |
| `TMES` | 123 | Leitor de diários e documentos, `FORM012` | `0x8C020BD8` |
| `ERMES` | 21 | Sala de operação, `FORM018`, `FORM019` e `FORM020` | `0x8C024998`, `0x8C024B78`, `0x8C024A8C` |
| `SHOP` | 13 | Loja, `FORM015` | tela 16, `0x8C027A8C` |
| `REVI` | 11 | Reviver amigos, `FORM031` | tela 34, `0x8C02B788` |
| `KMES` | 6 | Escolha do assassino, `FORM029` | tela 32, `0x8C07F530` |
| `SMES` | 6 | Evento do museu, `FORM032` | tela 35, `0x8C02C204` |
| `HB`, `HS`, `HC`, `HK`, `HM`, `HT` | 1, 1, 1, 3, 1, 2 | Aviso de entrada de cada atração, `FORM002`, `016`, `021`, `022`, `023`, `024` | telas 2, 17, 24, 25, 26, 27; início em `0x8C07C1C4` |
| `INDA1` | 7 | Narração de `FORM000`, com `FORM000.ADX` | tela 19, `0x8C06D886` e `0x8C06D9CC` |
| `INDA2` | 2 | Narração de `FORM003`, com `FORM003.ADX` | tela 20, `0x8C06F344` e `0x8C06F374` |
| `MC_WMES` | 6 | Avisos do cartão de memória, `FORM014` | `0x8C02116C` |

Totais: `ME_` 483 em 16 arquivos, `MC_` 6 em 1, `MJ_` 482 em 16. Nenhum registro inválido. A diferença de uma mensagem está em
`HK` (3 em inglês, 2 em japonês).

`INDA1` e `INDA2` são um caso à parte. O tempo das legendas está em `0x8C0BBED0` e `0x8C0BBF14`, com 7 e 2 chamadas, igual ao
número de mensagens. Mas os testes em `0x8C06DA4A` e `0x8C06F43C` só chamam a mensagem quando o idioma é 0. No jogo americano
elas nunca aparecem, e os 9 registros `ME_` estão vazios. Trocar o arquivo não basta: é preciso mudar esse teste no port.

## Legendas de cena `.EVE`

O arquivo é uma sequência de blocos `{marca, tamanho, dados}`, em pares `CMCK` e `POF0`. O `POF0` só corrige endereços. Dos
581 arquivos, 366 têm um `CMCK` (comandos) e 215 têm três:

| Posição do `CMCK` | Conteúdo |
|---|---|
| 0 | Comandos da cena, registros de 64 bytes |
| 1 | Mensagens em japonês |
| 2 | Mensagens em inglês |

**O jogo americano lê a posição 2.** `0x8C0772F0` abre o arquivo. O laço `0x8C077366` a `0x8C077384` procura o bloco de número
idioma + 1 com `0x8C05EC30` e o entrega ao leitor de mensagens em `0x8C01F2F4`. Com idioma 1, o resultado é sempre a posição 2.

**De onde vem o diálogo em inglês: do áudio.** `0x8C06B52E` monta o nome do arquivo de voz sem consultar o idioma, então existe
uma trilha só. O comando 7 dos eventos (`0x8C0776B6`) mostra a mensagem de número pedido. Ele é chamado do mesmo jeito nos dois
idiomas:

| | Japonês | Inglês |
|---|---:|---:|
| Posições de mensagem | 1.600 | 1.600 |
| Com texto | 1.579 | 57 (33 diferentes, em 44 arquivos) |
| Vazias | 21 | 1.543 |
| Chamadas de um comando 7 com texto | 1.577 | 56 |
| Chamadas de um comando 7 vazias | 21 | 1.542 |
| Com texto e nunca chamadas | 2 | 1 (`HB03A006.EVE`) |

O jogo americano já executa o tempo de cada legenda, só que com mensagem vazia. Preencher a posição 2 faz a legenda aparecer no
tempo que o jogo já tem, sem mudar código. O comando não mostra nada se o jogador desligar as legendas na tela de opções
(bit 0 de `0x8C1A3934`, gravado em `0x8C03A0B6`). O valor inicial é zerado em `0x8C035EC6`, ou seja, ligado.

Conferência das 215 cenas com posições de mensagem: 176 têm voz no `.AFS` e 39 em `.ADX` solto. A detecção local de idioma deu
inglês em 134 e nenhuma fala em 41; `HS08A000` ficou sem resultado seguro. As 39 soltas deram inglês. São cerca de 53 minutos
de fala nos `.AFS`. Das cenas com texto em inglês, 31 não têm fala. Esse número vem de reconhecimento automático, não de escuta
completa.

## Códigos especiais das mensagens

Uma mensagem é uma sequência de pares (página da fonte, letra) e de códigos a partir de `0x80`. O laço `0x8C01FB74` a
`0x8C01FB90` para em `0x80`. O desenho sai de `0x8C01F818`, com a tabela de saltos em `0x8C01F898`. A medida da linha sai de
`0x8C01F6C6`, com a tabela em `0x8C01F754`. Os endereços `0x8C01F890` e `0x8C01F74C`, citados antes, ficam poucos bytes antes
dessas tabelas. O estado fica em `0x8C16D658`.

| Código | Argumentos | Efeito provado | Rotina |
|---|---:|---|---|
| `0x80` | 0 | Fim da mensagem | `0x8C01FB74` |
| `0x81` | 0 | Mostra o indicador e espera o botão | `0x8C01F8BE`, lido em `0x8C01FBC4` |
| `0x82` | 0 | Quebra de linha | `0x8C01F8F2` |
| `0x83` | 1 | Quebra de linha com a altura do argumento | `0x8C01F91C` |
| `0x84` | 0 | Limpa a página | `0x8C01F948` |
| `0x85` | 2 | Escala horizontal e vertical, em % | `0x8C01F984` |
| `0x86` | 2 | Avanço da letra e altura da linha | `0x8C01F99C` |
| `0x87` | 4 | Cor própria: opacidade, vermelho, verde e azul, em % | `0x8C01F9BC`, cor em `0x8C01E876` |
| `0x88` | 1 | Cor pronta: paleta `0xE0` + argumento | `0x8C01F9EE` |
| `0x89` | 1 | Atraso entre letras, em quadros | `0x8C01F9FC` |
| `0x8A` | 1 | Entrada da letra: 0 direta, 1 gradual em branco, 2 gradual em amarelo, 3 rolando para cima | `0x8C01FA14`, tabela `0x8C0A8E4C` |
| `0x8B` | 0 | Fim de um trecho inserido; volta à mensagem | `0x8C01FA24` |
| `0x8C` | 0 | Insere o próximo trecho variável, da fila `0x8C16E150` | `0x8C01FA34`, fila em `0x8C01FE26` |
| `0x8D` | 1 | Insere o trecho fixo de número dado, da tabela de mensagens em uso (`0x8C16E144`); só é a seção 0 do `HREG` quando a mensagem vem do `HREG` | `0x8C01FA72` |
| `0x8E` | 2 | Significado não provado; a varredura dos registros USA encontrou dois bytes após o código | ainda não provado |
| `0x8F` | 0 | Letra de meia largura (avanço 15 em vez de 30) | `0x8C01FAB6` |
| `0x90` | 0 | Desliga a centralização e fixa a posição em 70, 132 | `0x8C01FAC6` |

Códigos a partir de `0x91` são ignorados. Nenhuma mensagem do disco usa `0x81`, `0x83`, `0x84` nem `0x8D`: o efeito deles vem só
da rotina. Não existe código de escolha ou resposta; isso fica na tela.

A fila de `0x8C` tem 8 trechos de 64 bytes. Um nome traduzido que entre por ela precisa caber em 64 bytes já codificado.

## Fonte

`0x8C01F0B4` abre `HREG.NTE` em inglês e `HREG.NTJ` em japonês. Cada um tem 11 páginas de 16 colunas por 8 linhas.

A fonte inglesa tem alfabeto simples, números, pontuação, kana e kanji. **Não tem letra acentuada, cedilha nem til.** A última
página (número 10) usa 2 das 128 posições; sobram 126 para letras novas, no mesmo arquivo e sem página extra. A largura da
letra é fixa por mensagem (`0x86` e `0x8F`), sem ajuste por letra. O desenho das letras novas é da etapa da fonte.

## Texto em imagens

As 3.883 texturas diferentes foram todas vistas em folhas de contato e passaram por leitura automática de letras. Não ficou
nenhuma sem ver. As que tinham letras na leitura automática e não na visual foram abertas de novo em tamanho maior. Texto miúdo
ou borrado pode ter escapado.

| Categoria | Imagens | Cópias no disco | O que é |
|---|---:|---:|---|
| `tela` | 132 | 146 | Palavras de menu, tela, aviso ou narração. É o que falta traduzir |
| `cenario` | 729 | 1.417 | Placa, cartaz, embalagem, livro e outros objetos com letras legíveis |
| `nome` | 28 | 70 | Só nomes próprios, números ou alfabeto |
| `marca` | 12 | 12 | Logotipo |
| `ilegivel` | 83 | 232 | Rabisco ou letra decorativa que não se lê |
| `fonte` | 15 | 22 | Páginas de `HREG.NTE` e `HREG.NTJ` |
| Total | 999 | 1.899 | As outras 2.884 não têm letras |

As imagens de `tela` por tipo de arquivo: 92 nas 36 telas `FORM*.SPC`, 20 em `TPIC.NJ` (menu do título, 5 itens em 4 estados),
13 em cenas `.PMC` (narração escrita), 5 em `YOMAKE*.PVR` (minijogo bônus) e 2 em `ITEM.NT`. O executável não cita `ITEM.NT` nem
`YOMAKE98.PVR`; o uso deles não está provado. `.CGM` só tem letras de cenário, nomes ou rabiscos.

Listas completas, sem o que está escrito em cada imagem:

- [`ib17-l1-texturas-por-arquivo.tsv`](ib17-l1-texturas-por-arquivo.tsv): os 973 arquivos com textura e a contagem por
  categoria.
- [`ib17-l1-texturas.tsv`](ib17-l1-texturas.tsv): cada cópia, com arquivo, posição, tamanho, categoria e número da imagem.
  Trocar uma imagem pede trocar todas as cópias com o mesmo número.

## Filme

`SFD000.SFD` é o único: 7,95 segundos, 320 por 240, vídeo MPEG-1 e áudio ADX. Foram vistos 8 quadros, um por segundo. O vídeo
abre em preto, mostra o logotipo de uma empresa com o nome por extenso e volta ao preto. Não tem legenda nem frase a traduzir.

## Créditos

`0x8C02C53C` abre `STAFF_FE` ou `STAFF_TE` em inglês e `STAFF_FJ` ou `STAFF_TJ` em japonês. A letra `F` ou `T` vem do bit 0 do
progresso (`0x8C0367B6`, `0x8C1A3A49`). O significado dela, provavelmente dois finais, não está provado. Os quatro arquivos
fecham no byte exato: 75 nomes e 48 cargos nos ingleses, 74 e 46 nos japoneses. São cadeias com o tamanho em 1 byte (até 255).

## Texto dentro do executável

Procura por frases em ASCII e Shift-JIS. Fora mensagens internas de erro, o que pode ir para a tela é:

- 11 palavras curtas do minijogo bônus, em `0x8C0A1B80` a `0x8C0A1BCC`, desenhadas por `0x8C097AC4` com a fonte da imagem
  `YOMAKE99`.
- 4 avisos do modo da câmera, a partir de `0x8C09FA50`, desenhados por `0x8C07F0F0` (chamada em `0x8C03DB7A`). Aparecem ao
  entrar numa área e ao trocar o modo. Achados na L2, com o jogo aberto.
- 4 rótulos do save que o console mostra no cartão de memória, em `0x8C09F1CC`, `0x8C09F1E0`, `0x8C09F294` e `0x8C09F2A8`.

## O que não pode ser trocado só com arquivo

| Item | Quantidade | Motivo | Caminho |
|---|---:|---|---|
| Voz | 669 `.AFS` e parte dos 57 `.ADX` | Só existe uma trilha, em inglês, e uma tradução de texto não a muda | Legenda na L5 |
| Legendas de `INDA1` e `INDA2` | 9 | O código só as mostra em japonês | Mudar o teste de idioma no port |
| Palavras do minijogo bônus | 11 | Estão dentro do executável, com espaço fixo | Trocar pelo port, ou deixar em inglês |
| Avisos do modo da câmera | 4 | Estão dentro do executável | Trocar pelo port, na L3 |
| Rótulos do save | 4 | Estão dentro do executável e são lidos pelo cartão de memória | Deixar como está |
| Palavras do resultado em `FORM033.SPC` | 1 imagem | Traz letras soltas, só as que formam as duas palavras do inglês | Redesenhar a imagem e provavelmente mudar a posição das letras no port |
| Logotipos em imagem e no filme | 12 imagens e 1 filme | São marcas | Não trocar |
| Nomes e números em imagem | 28 imagens | São nomes próprios | Não trocar |
| Letras ilegíveis | 83 imagens | Não há o que ler | Não trocar |

As imagens de `tela` e `cenario` podem ser trocadas, mas a palavra faz parte do desenho: não existe texto por trás. Cada idioma
precisa de uma imagem nova para cada uma. As de cenário ficam melhor em inglês, exceto quando o texto for pista da partida.

## O que continua sem prova

- Se a letra `F` ou `T` dos créditos corresponde aos dois finais.
- Se `ITEM.NT` e `YOMAKE98.PVR` chegam a aparecer.
- Se há fala na cena `HS08A000`.
- Quais imagens de cenário são pista necessária para avançar.
- A aparência em tela: nada foi trocado nem visto com o jogo aberto.

Nenhum desses pontos impede a L2. O que ela precisa daqui está provado: a grade da fonte, as posições livres, os códigos que
mudam avanço, altura da linha e escala, e a falta de acentos na fonte atual.

## Verificação

- `python -m unittest tools.dev.test_mapa_textos`: 6 testes com dados inventados, sem conteúdo do jogo.
- Varredura da cópia local com `tools/dev/mapa_textos.py`: nenhum `.MEB` inválido, 581 `.EVE` lidos sem falha, créditos fechados no
  byte exato, 3.883 texturas diferentes em 18.518 cópias.
- As 1.899 linhas da lista de texturas foram conferidas contra os arquivos: posição e tamanho batem em todas.
- Os testes do jogo não foram rodados: a mudança só tem documento e ferramenta de análise.
