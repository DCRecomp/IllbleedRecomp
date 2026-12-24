# Plano mestre — Illbleed Recompiled

Roteiro do repositório vazio ao produto nativo final, no padrão DCRecomp (`docs/padrao/01-PADRAO-ORGANIZACAO.md` da
organização, seção 6). As etapas organizam evidências e relatórios; o agente conclui uma, registra o resultado e segue
automaticamente, parando só numa decisão humana material (política ao final).

**Estado deste documento:** os critérios da IB00 à IB14 estão abaixo. Os da IB15 à IB20 e dos idiomas, com a ordem e as
dependências até a partida completa, estão em [`docs/planos/PLANO-ATE-A-PARTIDA.md`](docs/planos/PLANO-ATE-A-PARTIDA.md).

## Portões globais

Uma etapa só termina quando:

- todos os entregáveis existem;
- o nível mínimo de validação foi executado sem reduzir cobertura;
- `STATUS.md` e o relatório da etapa refletem fatos e limitações;
- dados privados continuam ignorados;
- as árvores de referência não foram alteradas;
- não existem mudanças não explicadas no pacote de revisão.

## Etapas

| Etapa | Resultado revisável | Validação mínima |
|---|---|---|
| IB00 | Fundação e governança | V0 |
| IB01 | Forense do disco e versão-alvo | V1 |
| IB02 | Extrator (GDI, CUE/BIN, CHD, CDI, .zip/.7z), manifestos e identidade do disco | V2 |
| IB03 | Decodificador e semântica SH-4 | V2 |
| IB04 | Análise e geração C++20 (AOT) | V2 |
| IB05 | Boot híbrido e primeiro quadro (contra o Flycast) | V2 |
| IB06 | Primeira fatia jogável e Builder inicial | V2 |
| IB07 | Fundação do port nativo e fronteiras medidas | V2 |
| IB08 | Arquivos nativos | V2 |
| IB09 | Tempo, eventos e tarefas | V2 |
| IB10 | Controles (SDL3) | V2 |
| IB11 | Saves | V2 |
| IB12 | Vídeo e filmes | V2 |
| IB13 | Render Vulkan (com recuo para software) | V2 |
| IB14 | Áudio | V2 |
| IB15 | Remoção do legado do produto | V3 |
| IB16 | Campanha completa gravada | V3 |
| IB17 | Remasterização (edições Original e Remastered) | V3 |
| IB17-L | Idiomas: português do Brasil, inglês, espanhol, francês, russo, japonês e chinês | V2 |
| IB18 | Linux nativo | V3 |
| IB19 | Gameplay editável e mods | V3 |
| IB20 | Produto e lançamento 1.0 | V3 |

## IB00 — Fundação e governança

Entregáveis: estrutura de pastas do padrão; `.gitignore`, `.gitattributes`, `LICENSE`, `LEGAL.md`, `README.md`,
`AGENTS.md`, `CLAUDE.md`, `ARCHITECTURE.md`, `ROADMAP.md`, `STATUS.md`, `VERSION`; `.recomp.json`;
`tools/dist/recomplauncher.json`; CMake mínimo com teste smoke; `third_party/README.md` e `docs/LICENCAS.md`.

Critério de saída: configure/build/test mínimo passa numa árvore limpa; caminhos privados recusados pelo Git.

## IB01 — Forense do disco

Entregáveis: para a imagem em `ISO/`, formato, faixas, IP.BIN (produto, versão, data, região), executável de boot com
tamanho e SHA-256, embaralhamento, base e entry point, Katana × Windows CE, lista de arquivos por tipo, formato dos
filmes e do áudio, bibliotecas do SDK por strings, comparação com o Blue Stinger; confirmação por uma segunda
ferramenta; `config/illbleed_<regiao>.toml`; `docs/relatorios/IB01-RELATORIO.md` só com metadados.

Critério de saída: hashes e listagem iguais em duas ferramentas independentes; versão-alvo registrada.

## Critérios de entrega da IB04 à IB14

O roteiro do Head Hunter define a sequência dos marcos. O plano do Blue Stinger fornece a arquitetura de migração
por interfaces nativas, adaptadores e provedores selecionáveis. Os resultados de validação são próprios de cada projeto.

| Etapa | Evidência para fechar |
|---|---|
| IB04 | O C++20 gerado passa pela compilação e pela vinculação. Relatórios registram a cobertura e os destinos ainda sem resolução. Testes executam desvios, chamadas e tabelas em programas sintéticos. |
| IB05 | A sequência de inicialização e o primeiro quadro concordam com uma captura de referência, dentro de tolerâncias documentadas. |
| IB06 | Um roteiro de entrada reproduz a chegada à primeira área controlável. O Builder reproduz a instalação local. |
| IB07 | Interfaces nativas ficam isoladas do estado SH-4. Adaptadores permitem medir e comparar os provedores. |
| IB08 | Leituras pelo provedor nativo devolvem os mesmos bytes e tratam arquivos ausentes e leituras parciais. |
| IB09 | Relógio, tarefas e fila nativa preservam a ordem observada dos eventos em execuções repetidas. |
| IB10 | Uma matriz cobre ações do teclado e do controle, zonas mortas, remapeamento e reconexão no SDL3. |
| IB11 | O último save válido é recuperável após falha de escrita. Carregamento, integridade e migração são testados. |
| IB12 | A validação cobre sincronização de imagem e som, proporção, término e interrupção da reprodução. |
| IB13 | Os backends Vulkan e de software executam o mesmo conjunto de comandos de renderização. Comparações cobrem quadros e desempenho. |
| IB14 | A saída nativa é validada por eventos de início e fim, níveis, mixagem, loops e sincronização. |

## Critérios de entrega da IB15 à IB20

O detalhe de cada subetapa está em [`docs/planos/PLANO-ATE-A-PARTIDA.md`](docs/planos/PLANO-ATE-A-PARTIDA.md).

| Etapa | Evidência para fechar |
|---|---|
| IB15 | Nenhum interpretador de CPU no executável do jogo, provado pelo mapa do vinculador. O jogo chega aos dispositivos só por serviços nativos com nome. Quadros, RAM e som iguais às referências. |
| IB16 | Uma campanha gravada pelo mantenedor é reproduzida sem janela até os créditos, sessão por sessão. A mesma gravação é conferida nas duas edições. |
| IB17 | Original e Remastered instalam do mesmo pacote e usam o mesmo núcleo. A Original passa nas referências da IB15. A rota gravada dá o mesmo estado de jogo nas duas. A tela mostra 60 imagens diferentes por segundo, fora os filmes, na velocidade certa do jogo. |
| IB17-L | Sete idiomas em menus, textos e legendas, onde for tecnicamente possível. O que não puder ser trocado é listado. Traduções não revisadas são marcadas e ficam fora do repositório. |
| IB18 | As referências são iguais no Windows e no Linux. O pacote instala num sistema limpo. O Vulkan é conferido numa placa real. |
| IB19 | Pacotes de mods são validados e não mudam o jogo quando ausentes. O projeto exportado compila. Cada função elevada tem duas evidências e é igual à gerada. |
| IB20 | Licenças, instalação, atualização, remoção e privacidade conferidas no pacote final. A 1.0 vem depois da campanha aprovada. |

## Notas da IB04 e da IB05

A IB04 registra os destinos inferidos pelo analisador e as transferências que dependem de dados.
O despacho da imagem completa resolve o endereço efetivo entre os blocos compilados.
A IB05 usa essa saída para validar a inicialização até o primeiro quadro.

### Fluxo de instalação de referência

O `BlueStinger-Recompiler.exe` recebe a imagem do disco e chama o Builder. O Builder
valida a edição, extrai os recursos, traduz o executável SH-4 em C++20, compila o alvo
nativo com CMake e verifica a instalação antes de publicar o executável.

O critério de entrega do `Illbleed-Recompiler.exe` segue esse fluxo. A IB04 cobre
a geração e compilação do C++ do executável da edição suportada. A IB05 cobre a
validação do primeiro quadro no ambiente nativo. A IB06 conecta essas etapas ao
seletor de disco e verifica a instalação resultante. `ib-standalone` e
`ib-render-preview` são ferramentas de teste dos componentes.

## Reuso das referências MIT

| Etapa | Referência |
|---|---|
| IB02 | `recomp-BStinger/tools/extractor` (GDI, CUE/BIN, CHD, CDI, .zip/.7z) |
| IB03–IB04 | `recomp-BStinger/translator`, `recomp-head-hunter/translator` |
| IB05–IB06 | `runtime/`, `app/`, `builder/`, `tools/dev` (oráculo Flycast) dos dois projetos |
| IB07–IB15 | `docs/PLANO-PORT-NATIVO.md` e `docs/N*-*.md` do BS; `docs/planos/HH07`–`HH15` do HH |
| IB16 | `docs/CAMPANHA.md`, `tools/dev/campanha.py`, `tools/dev/gravacoes.py` |
| IB17 | `docs/N9-PLANO.md` do BS |
| IB18 | `docs/N9-L-PLANO.md` do BS |
| IB20 | `docs/DISTRIBUICAO-COMPILADOR.md`, `docs/RECOMPILER-UI.md`, `docs/PUBLICACAO-GITHUB.md` do BS; `tools/dist` do HH |

## Política de decisões e revisão

Relatórios por etapa são checkpoints informativos. Uma pausa só é permitida quando a escolha não estiver resolvida
pelo plano e mudar materialmente: licença ou dependência permanente; arquitetura pública ou formato persistente;
versões ou discos suportados; fidelidade ou comportamento visível; operação destrutiva ou risco a dados do usuário;
escopo final; commit, publicação ou distribuição externa. Ao pausar, use `BLOQUEADA_DECISAO` e o formato
`DECISAO_NECESSARIA` do `AGENTS.md`.
