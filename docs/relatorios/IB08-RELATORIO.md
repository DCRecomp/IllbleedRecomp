# IB08 — Arquivos nativos

**Resultado: concluída em 29/11/2026.** O provedor nativo de disco serve os setores do jogo a
partir dos arquivos do volume ISO 9660, extraídos para o host, e de um índice pequeno. Ele
devolveu os mesmos bytes das faixas brutas em todos os setores de dados. Arquivos ausentes e
leituras parciais falham de forma explícita.

## Provedor

`runtime/include/ib/port/file_disc.hpp` (`ib_port`):
- **`scanDisc`** percorre o volume ISO 9660 da primeira faixa de alta densidade. Registra os
  arquivos (caminho, FAD e tamanho) e guarda no índice os setores que não pertencem a nenhum
  arquivo: área de sistema (IP.BIN), descritores de volume, tabelas de caminho, diretórios e a
  faixa de dados de baixa densidade.
- **`extractFiles`, `saveIndex` e `loadIndex`** gravam a árvore e o índice versionado
  (`IBDISC01`). Caminhos absolutos, com `..`, `\` ou `:` são recusados.
- **`FileTreeDisc`** implementa `DiscSource`. Os setores de arquivo vêm de
  `ib::native::readLocalFile`, e o último setor recebe zeros depois do fim do arquivo. Um setor
  de faixa de dados sem dono vale zero, e um setor fora das faixas de dados devolve
  `OutOfRange`. Arquivo ausente ou curto faz a leitura falhar (`Failed`) no primeiro setor que
  não pode ser fornecido. Os setores anteriores continuam válidos.

## Evidência

| Ensaio | Resultado |
|---|---|
| `us_file_disc`: todos os setores das faixas de dados, nativo contra GDI | 504.450 setores, 0 divergências, 0 falhas |
| Arquivos e setores de metadados no índice | 2.365 arquivos (mesmo número da IB02), 377 setores |
| Setores da faixa de alta densidade fora de arquivos | 30.060, todos iguais (zeros) nos dois provedores |
| Roteiro da IB06 com o provedor nativo em sombra | 10.806 setores, 0 divergências, quatro capturas inalteradas |
| `port_boundaries` (sintético) | metadados, preenchimento do último setor, setor sem dono, fora da faixa, arquivo curto (`Failed` com 1 setor válido), arquivo ausente e índice com caminho inseguro recusado |

## Instalação

O Builder ganhou a etapa `extract`. Ela lê as faixas na pasta de trabalho e grava
`Illbleed\data\files` e `Illbleed\data\disc.index`. Depois apaga as faixas brutas. O jogo
instalado usa `FileTreeDisc` e só recorre a `disc\*.gdi` em instalações antigas. A instalação
passou de 1,2 GB de faixas para 967 MB. A verificação headless e o teste `builder_install`
passaram com o novo formato. Com os dados privados, os 42 testes Release passaram.

## Limitações

- A faixa de áudio não é servida, como antes no GDI. O jogo não reproduz CD-DA no trecho
  validado.
- Cada setor abre o arquivo de novo. No roteiro, o custo foi de cerca de 0,04 ms por setor, e
  um cache de arquivo aberto ainda não foi necessário.
