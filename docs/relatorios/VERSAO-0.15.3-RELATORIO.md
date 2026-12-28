# Versão 0.15.3: o jogo não espera mais pela tela

**Situação: em preparação, não publicada.** Base: `main` em `7b0e397`, com o PR 29.

### 1. Objetivo e escopo

Levar ao jogador as correções do PR 29, nascidas do relato de lentidão na 0.15.2. As medições, as causas e os limites estão no
[relatório da lentidão](LENTIDAO-0.15.2-RELATORIO.md). A causa do relato não foi confirmada, e a versão não promete resolvê-la.
Ficam fora: 60 imagens por segundo (IB17.6), idiomas, IB18, resposta ao jogador e mudança na loja.

### 2. Arquivos alterados

Este PR só muda `VERSION.txt`, `STATUS.md`, este relatório e o rascunho das notas (`docs/notas/v0.15.3.md`). O código do jogo é o
do PR 29, já aceito.

### 3. Evidências e decisões

- O pacote é feito da `main`, no commit em que este PR for aceito, e a tag fica nesse mesmo commit.
- O pacote usa a mesma receita da 0.15.2. `chdman.exe` e as licenças de terceiros são os mesmos arquivos.
- Com 3 ou mais marcações no VirusTotal, a versão não sai.

### 4. Problemas encontrados e correções

O `STATUS.md` ainda dizia que a 0.15.2 não tinha sido publicada. Ela saiu em 28/12/2026, com a tag em `171359b`.

### 5. Testes executados

Ainda não. O que precisa passar antes de publicar:

- `ctest` completo no commit do pacote, com o Visual Studio;
- instalação limpa pelo zip, com o compilador portátil baixado de verdade;
- atualização da 0.15.2 pública com o compilador portátil: saves, configurações, mods, bugs e logs iguais;
- o jogo instalado aberto, com `illbleed.log` e `illbleed-anterior.log` certos e sem nome de usuário ou caminho de pasta;
- zip sem arquivo do jogo e analisado no VirusTotal;
- depois de publicar, o zip público igual ao testado.

### 6. Riscos e limitações

Os do relatório da lentidão: um PC só, sem AMD, Intel, notebook, Windows 10 nem monitor real abaixo de 60 Hz. Os programas
continuam sem assinatura digital.

### 7. Dados privados não versionados

Pacotes, instalações de teste e registros ficam em `tmp/r153/`. Nada do dono é usado: os testes rodam em cópias.

### 8. Critérios de saída

- [ ] Todos os testes da seção 5.
- [ ] Pré-lançamento publicado e conferido.

### 9. Próximos passos

Publicar, conferir e completar este relatório com os resultados.
