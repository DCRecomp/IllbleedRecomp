# Versão 0.15.3: o jogo não espera mais pela tela

**Situação: publicada como [pré-lançamento](https://github.com/DCRecomp/IllbleedRecomp/releases/tag/v0.15.3) em 28/12/2026.**
Tag `v0.15.3` em `2867739`: a `main` com os PRs 29 e 30.

### 1. Objetivo e escopo

Levar ao jogador as correções do PR 29, nascidas do relato de lentidão na 0.15.2. As medições, as causas e os limites estão no
[relatório da lentidão](LENTIDAO-0.15.2-RELATORIO.md). A causa do relato não foi confirmada, e a versão não promete resolvê-la.
Ficam fora: 60 imagens por segundo (IB17.6), idiomas, IB18, resposta ao jogador e mudança na loja.

### 2. Arquivos alterados

O PR 30 só mudou `VERSION.txt`, `STATUS.md`, este relatório e o rascunho das notas (`docs/notas/v0.15.3.md`). O código do jogo é o
do PR 29, já aceito.

### 3. Evidências e decisões

- O pacote foi feito da `main` em `2867739`, e a tag fica nesse mesmo commit.
- O pacote usa a mesma receita da 0.15.2. O `LEIA-ME.txt` ganhou uma linha: o que enviar se o jogo
  estiver lento. `chdman.exe` e as licenças de terceiros são os mesmos arquivos.
- Com 3 ou mais marcações no VirusTotal, a versão não sairia. Teve 0.

### 4. Problemas encontrados e correções

O `STATUS.md` ainda dizia que a 0.15.2 não tinha sido publicada. Ela saiu em 28/12/2026, com a tag em `171359b`.

### 5. Testes executados

Tudo em 28/12/2026, num PC só (Windows 11, Ryzen 7 9700X, RTX 5080), no commit `2867739`, o mesmo da tag.

| Teste | Resultado |
|---|---|
| `ctest` completo, Visual Studio | 105 de 105 em 447 s, nenhum pulado |
| Instalação limpa pelo zip, compilador portátil baixado de verdade em pasta nova | passou em 1.003 s; o download levou a maior parte dos primeiros 10 minutos |
| 0.15.2 pública, instalada com o compilador portátil, atualizada para a 0.15.3 | passou em 442 s, com cerca de 4 minutos na fila do outro download; 90 de 90 arquivos do jogador iguais byte a byte (saves, configurações, controles, mods, bugs e logs) |
| Jogo instalado, aberto duas vezes em cada instalação | chegou à tela de título com imagem; 60 campos por segundo depois da abertura; com placa e, na segunda vez da instalação limpa, por software. A segunda vez da atualizada foi curta, só para conferir os logs, e parou antes do título |
| `illbleed.log` e `illbleed-anterior.log` | o anterior é igual ao da vez anterior; sem nome de usuário, nome do PC ou caminho de pasta |
| Conteúdo do zip | só dois arquivos a mais que na 0.15.2 (`play_log.hpp` e `play_log.cpp`); nenhum arquivo do jogo |
| Microsoft Defender, no zip e nos três programas | nada encontrado |
| VirusTotal, no zip | [0 de 67](https://www.virustotal.com/gui/file/e21dfb4345bcf2c1b5a17154a218508b4b4714a9f33e6eba7cebd57f8c0ecc38) (a 0.15.2 tinha 1 de 68) |
| Zip público baixado de novo | idêntico ao testado |

Zip: `Illbleed-Builder-v0.15.3-Windows-x64.zip`, 8.108.005 bytes, SHA-256
`e21dfb4345bcf2c1b5a17154a218508b4b4714a9f33e6eba7cebd57f8c0ecc38`.

Depois de abrir o jogo atualizado, só mudaram o save que o próprio jogo grava ao abrir (`flash.sav` e a cópia dele) e os dois logs.

### 6. Riscos e limitações

Os do relatório da lentidão: um PC só, sem AMD, Intel, notebook, Windows 10 nem monitor real abaixo de 60 Hz. Os programas
continuam sem assinatura digital. Também não foram testados a tela da Recomp Store, um PC sem Visual Studio instalado e o
jogo do começo ao fim.

### 7. Dados privados não versionados

Pacotes, instalações de teste e registros ficam em `tmp/r153/`. Nada do dono é usado: os testes rodam em cópias.

### 8. Critérios de saída

- [x] Todos os testes da seção 5.
- [x] Pré-lançamento publicado e conferido.

### 9. Próximos passos

Resposta ao jogador e entrada na loja, que não fazem parte desta entrega. Se um jogador enviar os dois logs, eles dizem onde o
tempo foi. Depois, a IB17.6 (60 imagens por segundo).
