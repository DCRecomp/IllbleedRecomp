# Versão 0.15.0: preparação

**Situação: publicada como pré-lançamento em 28/12/2026** (tag `v0.15.0`, commit `f53ab82`). A versão pública anterior era a 0.14.6. Base: `main` em `967304d`, com o PR 24.
Testes feitos em 27/12/2026, num PC só (Ryzen 7 9700X, RTX 5080), que o dono usava ao mesmo tempo para outro jogo.

### 1. Objetivo e escopo

Testar o que faltava antes de publicar, corrigir o que impedisse a versão e montar o pacote. O risco principal: desde a
IB15.3 o `Illbleed.exe` não tem interpretador, então código não compilado vira erro. Só a rota do parque estava bem
exercitada. Ficam fora: 60 imagens por segundo (IB17.6), idiomas e a IB18 em diante.

### 2. Arquivos alterados

- `system/bus/boot_bus.cpp`: o ponteiro nulo do jogo (seção 4).
- `tests/unit/system_contract.cpp`: quatro checagens novas, que falhavam antes da correção.
- `tests/integration/ib_dev_scenes.cpp`: ferramenta de desenvolvimento que abre lugares, cenas e eventos pela memória,
  com regras do jogador, e mede imagem, som e tempo. O código dela vai no pacote com os outros testes, mas a instalação
  não a compila.
- `third_party/README.md`: "nothings/stb".
- `docs/notas/v0.15.0.md`: rascunho das notas.

### 3. Evidências e decisões

#### Código compilado

- **Lista fechada:** as 695.154 posições da imagem do jogo têm código compilado. Das 5.021 rotinas conhecidas, todas
  têm; dois endereços apontados pela busca eram tabelas de dados. As quatro rotinas que o jogo copia para a RAM também.
- **Executado de fato:** a soma de todas as execuções entrou em 3.156 das 5.021 rotinas (63%). As outras 37% estão
  compiladas, mas nenhum teste passou por elas.
- **Instruções interpretadas:** zero em todas as execuções.

#### Cobertura fora do parque

"Pela memória" quer dizer que a ferramenta pediu o lugar ou a cena ao jogo, sem jogar até lá. 60 campos são um segundo
de jogo.

| O que foi aberto | Como | Tempo de cada um | Resultado |
|---|---|---|---|
| Rota até o parque, com o filme de abertura | jogo normal | 7.200 campos | sem erro |
| 6 fases, da entrada | pela memória | 7.200 campos | 6 de 6 |
| 24 caminhadas nas fases | pela memória, depois botões | 9.000 campos | 24 de 24 |
| 12 passagens entre lugares | pela memória | 10.800 campos | 12 de 12 |
| 39 telas e modos do jogo (0 a 38) | pela memória | 2.400 campos | 37; a 14 e a 31 encerram o jogo fora de hora |
| 87 lugares do jogo | pela memória | 3.600 campos | 87 de 87 |
| 129 arquivos de cena de história | pela memória | até o fim da cena, de 411 a 26.668 campos | 127; 3 deles só depois da correção |
| 297 pares de evento e lugar | pela memória | até 5.400 campos | 290; nos outros 7 o lugar era o errado |
| 5 combates (HB02B, HB03A, HB05A duas vezes, HS08A) | início pela memória, depois botões | 7.200 campos | 5 de 5; o de HB03A foi até o GAME OVER |
| Chefe: aranha gigante (HK17A), 5 inícios | início pela memória, depois botões | 7.200 campos | 5 de 5 |

- **Os 7 pares com erro:** o jogo volta sozinho ao menu do console, porque a cena pede coisas que aquele lugar não tem.
  Os mesmos eventos passam no lugar certo.
- **Os 2 arquivos de cena que não passam sozinhos:** `HK08A` não está na tabela do jogo, e `HH00A` passa quando é aberto
  pelos eventos 260, 261 e 300 a 305 da tabela.
- **58 dos 326 eventos da tabela não têm arquivo de cena.** O próprio jogo recusa a abertura forçada. Não foram
  exercitados.
- **Filme:** o disco só tem um, o da abertura.

#### As duas edições

Oito cenas fora da rota do parque, nas duas edições, com Vulkan e com software. Foram 32 execuções, uma de cada vez, com
45 a 56 segundos de jogo cada. Todas terminaram sem erro. Os números são o trabalho médio por campo, a média do pior
segundo (os dois em milissegundos; o limite é 16,7) e quantos segundos passaram do limite. O PC rodava outro jogo pesado.

| Cena | Remastered, Vulkan | Original, Vulkan | Remastered, software | Original, software |
|---|---|---|---|---|
| Combate (HB03A) | 8,2 / 11,1 / 0 | 8,3 / 11,6 / 0 | 19,7 / 35,3 / 23 | 19,3 / 32,3 / 22 |
| Início da fase HC (HC00A) | 9,5 / 11,7 / 0 | 6,7 / 7,9 / 0 | 18,3 / 29,0 / 19 | 12,6 / 17,2 / 1 |
| Cena e combate (HS08A) | 8,5 / 10,0 / 0 | 7,5 / 9,5 / 0 | 13,7 / 23,5 / 9 | 13,4 / 22,8 / 12 |
| Cena de história (HT11A) | 8,1 / 11,7 / 0 | 6,7 / 8,9 / 0 | 14,8 / 26,2 / 7 | 12,2 / 25,9 / 6 |
| Chefe aranha (HK17A) | 7,9 / 13,0 / 0 | 8,2 / 10,1 / 0 | 15,9 / 34,4 / 15 | 12,5 / 20,0 / 5 |
| Corredor da fase HM (HM04A) | 10,5 / 12,0 / 0 | 7,7 / 10,3 / 0 | 22,1 / 35,0 / 35 | 17,4 / 28,3 / 23 |
| Cena de história (HH00A) | 8,4 / 10,2 / 0 | 7,4 / 9,3 / 0 | 15,6 / 19,4 / 17 | 13,0 / 16,3 / 0 |
| Parque, portão do museu (HZ04A) | 11,1 / 15,1 / 0 | 8,1 / 10,6 / 0 | 21,4 / 33,0 / 36 | 15,0 / 19,3 / 18 |

- **Ritmo:** com o Vulkan, nenhum segundo passou do limite. O software passou em quase todas as cenas, nas duas edições.
- **Imagem:** foram vistas 9 a 13 imagens por execução. As quatro versões mostram a mesma cena, sem objeto faltando. O
  Vulkan e o software são iguais a olho.
- **16:9:** a Remastered mostra mais cenário dos lados em todas, inclusive no chefe e nas cenas de história. O mostrador
  fica no meio e nada some nas bordas.
- **Som:** o mesmo nível nas quatro versões de cada cena, com som em todas.

#### Atualização por cima da 0.14.6

O jogo foi instalado com o pacote público da 0.14.6, numa pasta com acento, e atualizado com o da 0.15.0.

- **Saves:** os quatro arquivos ficaram idênticos, byte a byte. O lugar dos saves também foi mantido.
- **Configurações e controles:** idênticos.
- **Edição:** a instalação atualizada fica como Original.
- **Save feito dentro da 0.14.6:** dois saves foram criados pelo próprio jogo na 0.14.6, um deles na janela. Os dois
  aparecem no LOAD GAME da 0.15.0. O da janela foi carregado e jogado. Isso fecha a ressalva da IB15 e a falta apontada na
  issue 25.
- **O que a atualização apaga:** `bugs/`, `logs/` e `mods/` (seção 6).

#### Instalação pelo pacote final

O pacote sai do próprio commit deste relatório, então o tamanho, o SHA-256 e o resultado de cada instalação ficam na
descrição do PR. O roteiro: compilador portátil e Visual Studio, pasta com acento e o perfil da Recomp Store com as duas
edições; depois, abrir o jogo instalado na janela e ver o filme de abertura.

### 4. Problemas encontrados e correções

**Três cenas paravam com erro por um ponteiro nulo do jogo.** Em `HS00A`, `HM01A` e `HM02A`, abertas fora de ordem, o jogo
usa um ponteiro que ainda vale zero. No Dreamcast, o endereço zero é a memória de início do console: ler dá um valor
qualquer e escrever não faz nada. Aqui a partida terminava com erro. Agora, com as regras do jogador, a leitura dá zero, a
escrita é ignorada e o caso fica no registro. No modo estrito dos testes continua sendo erro. As quatro checagens novas
falhavam antes e passam agora, e as três cenas vão até o fim.

### 5. Testes executados

`ctest` completo no commit da correção (`2948ed1`): 98 de 98, nenhum pulado, em 656 segundos. Rodaram, entre outros,
`builder_install`, `native_render_vulkan`, `picture_quality_vulkan` e `us_input_route_vulkan`. Os commits seguintes só mudam
textos; o resultado no commit final fica na descrição do PR.

### 6. Riscos e limitações

- **A campanha inteira não foi jogada.** Quase tudo fora do parque foi aberto pela memória. Um jogador pode chegar a um
  estado que nenhum teste montou.
- **Recompilar apaga `bugs/`, `logs/` e `mods/`.** O instalador só leva da instalação antiga os saves, os controles e as
  configurações (`builder/builder_core.cpp`, passo de instalação). Já era assim na 0.14.6, mas agora também vale para
  pacotes de texturas. Não trava o jogo nem estraga saves, então foi só listado; as notas avisam. Corrigido na
  [0.15.1](VERSAO-0.15.1-RELATORIO.md).
- **O render por software não mantém 60 campos por segundo em muitas cenas**, nas duas edições.
- As medidas foram feitas com outro jogo pesado aberto. Sozinho, o PC faria melhor.
- Não testados: pacote de texturas de jogador, PC fraco, PC sem Visual Studio e a tela da própria Recomp Store.
- A revisão do Codex não estava disponível.

### 7. Dados privados não versionados

Instalações, saves de teste, imagens e registros ficam em `tmp/r150/`.

### 8. Critérios de saída

- [x] Fases, lugares, cenas, combates, um chefe e o filme abertos fora do parque.
- [x] Atualização da 0.14.6 e save feito nela.
- [x] `ctest` completo, sem teste pulado.
- [ ] Instalações limpas pelo pacote deste commit: resultado na descrição do PR.
- [ ] Publicação: depende do aceite do PR.

### 9. Próximos passos

Publicar a 0.15.0 depois do aceite. Depois, IB17.6 a IB17.9.
