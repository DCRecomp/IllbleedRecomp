# Versão no menu principal e aviso de jogo desatualizado

**Situação: PR para revisão, sem versão nova.** Base: `main` em `ae625e1` (0.15.3 mais os 60 FPS do PR 32), 28/12/2026.

### 1. Objetivo e escopo

O RecompLauncher pode baixar um Builder novo e o jogo compilado continuar antigo, sem nada na tela dizer isso. Agora o menu
principal mostra a versão do jogo e avisa quando há uma mais nova. Ficam fora: gerar o jogo sem a imagem do disco,
baixar ou instalar versões, e a tela do próprio launcher.

### 2. Arquivos alterados

- `native/version_notice.*` (novos): comparar versões, achar o Builder ao lado, ler a lista do GitHub, escolher o texto e saber
  se o menu está na tela.
- `native/https_get.*` (novos): o acesso HTTPS que já existia no Builder; `builder/https_download.cpp` agora o usa.
- `app/illbleed_main.cpp`, `app/bug_recorder.*`: as duas janelinhas, iguais às do aviso do F5.
- `app/settings_menu.*`, `native/game_settings.*`: a opção para desligar.
- Testes: `tests/unit/version_notice.cpp`, `tests/integration/version_menu.cpp` (novos), `tests/unit/game_settings.cpp`.
- `README.md`, `STATUS.md`.

### 3. Evidências e decisões

- **Qual tela é o menu.** O programa do título guarda o estado dele em `0x8c1a5c30`: 3 é PRESS START e 4 é NEW GAME / LOAD GAME /
  OPTIONS. Só esses dois valem. O jogo apenas lê esse número; não escreve nada.
- **Por cima, não dentro.** A versão e o aviso são janelas próprias sobre a do jogo. A imagem, as gravações, os replays e a
  memória do jogo não mudam, e os cliques passam por elas.
- **A versão é a do executável**, gravada na compilação.
- **O Builder é procurado pela posição**, não por caminho gravado: na pasta do jogo e nas duas acima, porque pelo launcher o jogo fica em
  `jogo\Illbleed` dentro da pasta do Builder. A versão vem do próprio programa e só vale se ele disser que é deste projeto.
- **Comparação por número:** 0.9.7-9 é menor que 0.9.7-18. Igual, mais antiga ou ilegível não avisa.
- **Um aviso por vez:** se o Builder ao lado é mais novo, só ele aparece.

| Situação | Texto |
|---|---|
| Builder mais novo, fora do launcher | Versão X baixada, mas o jogo ainda é a Y. Gere o jogo de novo pelo Builder. |
| Builder mais novo, no launcher | Versão X baixada, mas o jogo ainda é a Y. Gere o jogo de novo pelo launcher, com a imagem do disco configurada. |
| Versão nova no GitHub, só fora do launcher | Há uma versão nova: X. Esta é a Y. Mais o endereço da página de versões. |

- **Internet:** uma consulta por abertura, em segundo plano, com espera de 4 segundos em cada etapa e 10 no total da leitura. Ela não acontece com
  `RECOMPLAUNCHER=1`, com a opção desligada nem com `--gravar`. O pedido leva só o nome do programa.
- **Idiomas:** português e inglês, como o menu de configurações.

### 4. Problemas encontrados e correções

- As primeiras capturas saíram sem os avisos. O defeito era do roteiro de captura, que punha a janela do jogo na frente das janelinhas.
  No jogo elas ficam por cima, também ao entrar e sair da tela cheia, conferido pela ordem das janelas do Windows.
- A faixa de cima já era usada pelos textos do início e do F5: o aviso espera esses textos saírem.

### 5. Testes executados

Só o que esta mudança toca. **A suíte completa não rodou.** Depois de juntar os 60 FPS, rodaram de novo `version_notice`, `version_menu`,
`game_settings`, `middle_picture`, `play_log` e, na janela real, os casos normal, com cada aviso e com a opção desligada. O compilador portátil, a tela
cheia e o desenho por software foram conferidos antes dessa junção.

| O que rodou | Por quê | Resultado |
|---|---|---|
| `version_notice` | comparação, Builder mais novo, igual, antigo, ausente e de outro projeto, lista do GitHub, com e sem launcher, sem internet, servidor mudo | passou |
| `version_menu` | o aviso só no menu; o jogo igual com e sem a leitura: 1.809 campos no caminho de OPTIONS e 2.569 no de jogo novo | passou |
| `game_settings` | a opção nova é salva e lida | passou |
| `portable_download`, `builder_choices`, `program_identity` | o acesso HTTPS do Builder mudou de lugar | passaram |
| `ib15_product_roles` e os 3 casos negativos | os programas do pacote ganharam uma biblioteca | passaram |
| Compilador portátil: jogo, `version_notice`, `portable_download` | é o compilador do jogador | passaram; o jogo abriu, mostrou a versão no menu e leu a lista do GitHub |

Janela real, com um jogo de teste marcado como 0.15.2 e o Builder 0.15.3 (menu da versão certa e do aviso certo em cada um):

| Caso | Versão | Aviso | Conexões |
|---|---|---|---|
| Original e Remastered, tudo igual | sim | não | sim |
| Builder mais novo, fora do launcher (Vulkan e software) | sim | do Builder | sim |
| Builder mais novo, no launcher (as duas edições) | sim | do launcher | **nenhuma** |
| Sem Builder, versão nova no GitHub (as duas edições) | sim | da internet | sim |
| Sem Builder, no launcher | sim | não | **nenhuma** |
| Opção desligada | sim | não | **nenhuma** |

O `version_notice` do compilador portátil foi rodado à mão, com o Builder do Visual Studio: o Builder não compila com o portátil, e isso é
anterior a esta mudança.

Nos 12 segundos depois de escolher OPTIONS ou NEW GAME, nada apareceu. Com o menu de configurações aberto, também não.
Em 640x480, em 1707x960 e em tela cheia de 1080 linhas, os textos cabem sem tocar o logotipo nem as opções.

**Não rodou:** a suíte completa, a revisão independente do Codex (limite de uso até 29/12/2026, 8h), a instalação completa pelo Builder e o jogo dentro do RecompLauncher de verdade (foi simulado com
`RECOMPLAUNCHER=1`). Os textos em inglês foram conferidos por teste, não na tela.

### 6. Riscos e limitações

- O GitHub responde a 60 consultas por hora para cada endereço de internet. Passado o limite, nada aparece até a hora seguinte. Isso aconteceu de
  verdade nos testes, e o jogo seguiu normal.
- O ROG Ally não foi acessado. A tela cheia de 1080 linhas daqui tem a mesma altura, mas é um monitor maior.
- Um jogo já compilado antes desta mudança não ganha o aviso: ele só existe a partir da primeira versão que o tiver.
- Se o Builder não estiver na pasta do jogo nem nas duas acima, o aviso local não aparece.

### 7. Dados privados não versionados

Capturas, programas e instalações de teste ficam em `tmp/rver/`. As capturas têm imagens do jogo e não entram no repositório.
Nenhum arquivo, save ou configuração do dono foi tocado.

### 8. Critérios de saída

- [x] Versão no menu das duas edições, sem mudar o jogo.
- [x] Aviso local, com e sem launcher.
- [x] Aviso da internet só fora do launcher, com opção para desligar.
- [x] Capturas do menu normal e com cada aviso.
- [ ] Revisão do PR.

### 9. Próximos passos

Revisão do PR. Depois de publicada, conferir no ROG Ally o caso que deu origem ao pedido.
