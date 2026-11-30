# IB11 — Saves

**Resultado: concluída em 29/11/2026.** O jogo tem um cartão de memória (Visual Memory) na porta A.
O cartão e a flash do console ficam em contêineres versionados com CRC, e a geração anterior é
mantida como backup. Depois de uma escrita que falhou ou ficou pela metade, o último save válido
é carregado. Carregamento, integridade e migração têm testes.

## Implementação

- **`legacy/boot/vmu.*`:** o VMU no slot 1 da porta A, com as funções de armazenamento, LCD e
  relógio do Maple:
  - informações do dispositivo e do meio;
  - leitura e escrita de blocos de 512 bytes em quatro fases;
  - leitura do relógio.

  O controle passa a anunciar o slot ocupado. Um cartão novo é formatado vazio: raiz no bloco 255,
  FAT no 254, diretório do 253 ao 241 e 200 blocos de usuário.
- **`native/include/ib/save_store.hpp` (`ib_native_files`):** cada save vira `<nome>.sav`, com
  identificador `IBSAVE01`, versão, tipo, tamanho, CRC-32 e o conteúdo. A gravação faz três
  passos:
  1. copia a geração atual válida para `<nome>.sav.bak`;
  2. grava a nova geração ao lado do arquivo;
  3. troca os arquivos por renomeação (`replaceSaveFile`).

  O carregamento tenta o atual, depois o backup e depois a migração. Uma imagem bruta
  `<nome>.bin` do tamanho certo (versão 0) é migrada, e o original é mantido. Se nada for válido,
  o cartão começa vazio, sem apagar arquivos.
- **`Illbleed.exe`:** usa `save\flash.sav` (a flash do console) e `save\vmu_a1.sav` (o cartão).
  O cartão é gravado 60 campos depois da última escrita do jogo e ao sair. Quando um backup é
  usado, o jogo avisa. O `flash.bin` bruto das instalações da IB06 foi migrado no ensaio.

## Evidência

| Ensaio | Resultado |
|---|---|
| `native_saves`: contêiner | ida e volta, segunda geração, backup com a geração anterior |
| `native_saves`: escrita que falhou (diretório de preparação ocupado) | erro reportado; o atual continua válido e carrega |
| `native_saves`: escrita pela metade (atual truncado) | carrega o backup, com a nota `truncated` |
| `native_saves`: integridade | bit trocado (`CRC mismatch`), versão desconhecida e tipo de save diferente recusados; com as duas gerações inválidas o cartão começa vazio |
| `native_saves`: migração | imagem bruta migrada e o original mantido; na segunda carga vem do contêiner; tamanho errado não migra |
| `native_saves`: protocolo pelo barramento Maple | controle anuncia o slot 1; estado e informações do cartão; escrita de um bloco em quatro fases e leitura de volta; FAT do cartão vazio |
| `us_card_boot` (jogo, 300 leituras do controle) | o jogo leu 16 blocos do cartão (raiz, FAT e diretório) e mostrou "Could not perform autoload." em vez do aviso de cartão ausente |

Com os dados privados, os 45 testes Release passaram. O teste longo do Builder não foi repetido
nesta rodada.

## Limitações

- Nenhum save gerado pelo próprio jogo foi validado de ponta a ponta. O jogo só grava em pontos
  de save dentro das atrações, e o roteiro ainda não chega lá. Sair do menu de opções não grava.
  A escrita foi validada no protocolo e no armazenamento.
- Um cartão só (A1). O LCD e o relógio do VMU não têm efeito além das respostas.
