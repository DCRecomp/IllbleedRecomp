# IB17-L1: mapa estrutural dos textos

Este relatório registra somente contagens, formatos e limites. Nenhum texto, transcrição, imagem ou áudio do jogo é
incluído. As contagens vêm de uma cópia local fornecida pelo usuário; a saída detalhada de endereços e CRC-32 fica em
`tmp/l1/inventario-local.tsv` e não deve ser versionada.

## Inventário

| Grupo | Quantidade observada | Origem e formato | Situação para troca |
|---|---:|---|---|
| Mensagens codificadas (função de cada tabela ainda não provada) | 483 entradas `ME_` em 16 arquivos `.MEB`; 6 `MC_` em 1; 482 `MJ_` em 16 | Tabelas de offsets little-endian; `ME_HREG.MEB` e `MJ_HREG.MEB` têm dois níveis. Cada registro usa pares de bytes para glifos e códigos de controle | Endereçáveis por arquivo, índice, offset e CRC-32 no inventário local. A função exata de cada tabela/tela não foi provada só pelo formato; ver lacunas abaixo. |
| Eventos e diálogos | 215 de 581 arquivos `.EVE` têm blocos `CMCK`; 430 blocos e 1.600 registros em cada uma das duas posições | Contêiner de evento com offsets relativos e mensagens codificadas em pares de bytes. Foram observados 1.543 registros de preenchimento na posição atribuída ao inglês, e 57 com conteúdo não vazio (33 únicos) | Endereços e CRC-32 locais. A associação da primeira posição a japonês e da segunda a inglês é uma inferência estrutural apoiada na distribuição dos glifos e preenchimentos; não é um rótulo explícito provado no contêiner. |
| Créditos | `STAFF_FE.DAT` e `STAFF_TE.DAT`: 75 nomes e 48 cargos cada; `STAFF_FJ.DAT` e `STAFF_TJ.DAT`: 74 nomes e 46 cargos cada | Tabelas de strings com comprimento de 1 byte, seguidas por registros de sequência de 16 bytes; os quatro arquivos fecham exatamente no limite analisado | Nomes e cargos têm offsets e CRC-32 locais. O formato de texto é substituível em princípio; limites visuais e significado dos registros de sequência ainda precisam de prova. |
| Texto gravado em imagens | 3.883 payloads `PVRT` distintos em 18.518 ocorrências, dentro de 88 `.CGM`, 79 `.NJ`, 101 `.NT` e outros arquivos | Texturas PowerVR embutidas em arquivos de cena, interface e recursos | Não há contagem confiável de imagens que realmente contêm texto. Texto rasterizado não é uma mensagem `MEB`/`CMCK`; exige substituição gráfica em etapa posterior e validação contra a textura original do usuário. |
| Filmes e legendas | 1 arquivo `.SFD`; nenhuma tabela de legenda separada foi identificada neste inventário | Fluxo de vídeo/áudio do disco | Não substituível pelo mapa de mensagens atual. Não foi provado se há texto queimado no vídeo, nem se existe faixa/legenda interna; inspeção do filme fica pendente. |
| Falas sem texto na tela | Não contadas como strings | Áudio distribuído em `.ADX`/`.AFS` e referências de evento | Não são texto visível substituível em L1. Legendas sincronizadas pertencem à L5 e exigem conferir o áudio. |

Os grupos `ME_`, `MC_` e `MJ_` parecem formar conjuntos correspondentes, mas a igualdade de propósito entre cada par não foi provada para todas as telas. Portanto, esta etapa não declara cobertura completa de cada tela de save, menu, item ou mensagem.

## Códigos especiais das mensagens

O decodificador registra `0x80` e `0x8B` como terminadores porque o fluxo de leitura para neles. O tamanho dos argumentos abaixo
foi confirmado pela tabela de desvio observada no executável (`0x8C01F74C` e `0x8C01F890`). Isso prova somente o tamanho do
campo, não o efeito em tela. O nome/efeito sem prova permanece explicitamente desconhecido.

| Código | Bytes de argumento observados | Leitura comprovada |
|---|---:|---|
| `0x80` | 0 | Termina um registro no decodificador. |
| `0x81` | 0 | Efeito semântico não provado. |
| `0x82` | 0 | Efeito semântico não provado. |
| `0x83` | 1 | Efeito semântico não provado. |
| `0x84` | 0 | Efeito semântico não provado. |
| `0x85` | 2 | Efeito semântico não provado. |
| `0x86` | 2 | Efeito semântico não provado. |
| `0x87` | 4 | Efeito semântico não provado. |
| `0x88` | 1 | Efeito semântico não provado. |
| `0x89` | 1 | Efeito semântico não provado. |
| `0x8A` | 1 | Efeito semântico não provado. |
| `0x8B` | 0 | Termina um registro no decodificador. |
| `0x8C` | 0 | Efeito semântico não provado. |
| `0x8D` | 1 | Efeito semântico não provado. |
| `0x8E` | 4 | Efeito semântico não provado. |
| `0x8F` | 0 | Efeito semântico não provado. |
| `0x90` | 0 | Efeito semântico não provado. |

## Limites e próximo trabalho

- O mapa estrutural cobre mensagens `MEB`, registros `CMCK` de `.EVE` e as duas tabelas textuais de créditos. Não prova que
  todo texto mostrado durante a partida esteja nessas fontes.
- Não foi feito OCR nem inspeção visual completa de texturas, telas, créditos ou filmes. Logo, a contagem de texto em imagem
  e a presença de legendas em filme continuam desconhecidas.
- Nenhum texto de jogo foi adicionado ao repositório; identificadores, offsets, CRC-32 e glifos ficam apenas no arquivo local.
- A L1 não traduz nem altera conteúdo do disco. Os formatos de pacote e fonte precisam ser fechados nas etapas posteriores.

## Verificação

O analisador foi exercitado com buffers sintéticos inventados por `python -m unittest tools.dev.test_mapa_textos`. A varredura
local da cópia do usuário reportou zero registros inválidos nos três grupos `.MEB`, conferência de limite exato nos quatro
arquivos de créditos e 215 arquivos `.EVE` com blocos reconhecidos. Isso não valida toda a campanha nem a apresentação visual.
