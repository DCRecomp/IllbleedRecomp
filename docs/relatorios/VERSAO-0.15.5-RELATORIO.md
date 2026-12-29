# Versão 0.15.5: sombra de contato mais leve

**Situação: publicada como pré-lançamento em 29/12/2026.** Base: `main` em `e005258`, com o PR 35.

- **Versão:** [v0.15.5](https://github.com/DCRecomp/IllbleedRecomp/releases/tag/v0.15.5), tag em `e24929c`, o primeiro commit do PR 36.
- **Pacote:** `Illbleed-Builder-v0.15.5-Windows-x64.zip`, 8.130.117 bytes.
- **SHA-256:** `555ab68026957b2e9635a0b475f330292eb50f869677e14810e4a556c5829091`.

### 1. Objetivo e escopo

Levar ao jogador a sombra de contato mais leve ([IB17.4, item 10](IB17-RELATORIO.md)). Ficam fora: os idiomas, outras
melhorias de desempenho, a loja e o ROG Ally.

### 2. Arquivos alterados

Só `VERSION.txt`, `README.md`, `STATUS.md`, este relatório e as notas (`docs/notas/v0.15.5.md`). O código do jogo é o de
`e005258`.

### 3. Decisões

- Depois do commit do pacote, o PR 36 só mudou este relatório e as notas. Ele entrou com merge commit (`930ec66`), para a
  tag ficar no histórico.
- O fechamento (este relatório, o `STATUS.md` e as notas com o VirusTotal) foi num PR só de documentação, depois da
  publicação.
- O pacote usa a mesma receita da 0.15.4.
- O jogo foi aberto só na RTX 5080. A placa integrada ficou de fora porque outro jogo estava aberto, e o driver dela já
  travou nesta máquina com dois jogos.

### 4. Testes executados

Só os do pacote, em 29/12/2026, num PC só (Windows 11, Ryzen 7 9700X, RTX 5080). A suíte completa não foi repetida: o
código do jogo é o do PR 35, já aceito.

| Teste | Resultado |
|---|---|
| Instalação nova pelo zip, edição Remastered, compilador portátil baixado de verdade em pasta vazia | passou em 870 s |
| 0.15.4 pública instalada do mesmo jeito e atualizada para a 0.15.5, edição Original | atualização passou em 273 s; 89 de 89 itens do jogador iguais logo depois (saves, mods, gravações, registros, configurações e controles) |
| Instalação nova, primeira abertura | `v0.15.5` no menu principal, sombra desligada por padrão |
| Instalação nova, sombra | ligada pelo menu do jogo e salva; o jogo abriu de novo com ela ligada; na entrada do parque, desligada pelo menu e salva |
| Instalação atualizada, sombra | a 0.15.5 abriu com a sombra ligada nas configurações da 0.15.4; na entrada do parque, desligada pelo menu e salva |
| Imagem do parque com e sem a sombra (`2x`, `4x`, `16x`) | a sombra aparece no pé dos muros, da grade e das lápides; nada quebrado na imagem |
| `illbleed.log` das duas | sem erro, sem nome de usuário e sem caminho de pasta |
| Conteúdo do zip | quatro arquivos de shader a mais e um a menos que na 0.15.4, os do PR 35; nenhum arquivo do jogo nem caminho pessoal |
| Microsoft Defender, no zip e nos três programas | nada encontrado |
| VirusTotal, no zip, antes de publicar | [0 de 66](https://www.virustotal.com/gui/file/555ab68026957b2e9635a0b475f330292eb50f869677e14810e4a556c5829091) |
| Zip público baixado de novo | idêntico ao testado |

As instalações rodaram com outras compilações ao mesmo tempo, então os tempos não servem de comparação. Os saves do teste
são o arquivo criado pelo próprio jogo ao abrir e três arquivos inventados.

### 5. O que não foi testado

- O ganho de velocidade neste pacote: ele foi medido no PR 35, com o mesmo código do jogo, na placa integrada.
- O ROG Ally, o RecompLauncher de verdade e a janela do Recompiler.
- Cenas mais pesadas com a sombra, outras placas integradas, PC lento de verdade e Windows 10.
- Carregar, depois da atualização, um save feito numa fase.
- Disco em `.gdi` neste pacote (foi usado `.chd`).

### 6. Reversão

Tirar a versão do ar deixa a 0.15.4 como a mais nova. Instalar a 0.15.4 por cima da 0.15.5 não foi testado.
