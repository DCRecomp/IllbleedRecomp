# Versão 0.15.1: recompilar sem perder arquivos do jogador

**Situação: publicada como pré-lançamento em 28/12/2026**
([v0.15.1](https://github.com/DCRecomp/IllbleedRecomp/releases/tag/v0.15.1)). Base: `main` em `c378067`, com o PR 26.
Testes feitos em 27 e 28/12/2026, num PC só (Ryzen 7 9700X, RTX 5080).

### 1. Objetivo e escopo

Recompilar ou trocar de edição não pode mais apagar os pacotes de texturas (`mods`), as gravações do F5 (`bugs`) e os
`logs`. Se a instalação falhar, o jogo anterior tem de continuar no lugar, com tudo dentro. Ficam fora: 60 imagens por
segundo (IB17.6), idiomas e a IB18 em diante. O jogo em si não muda.

### 2. Arquivos alterados

- `builder/install_package.hpp` e `.cpp` (novos): a troca do jogo instalado pelo novo e a recuperação.
- `builder/builder_core.cpp`: usa os dois; a gravação de `instalacao.toml` agora é conferida.
- `builder/main_gui.cpp`: a pergunta de substituir e a mensagem de erro dizem o que fica.
- `tests/unit/install_package.cpp` (novo) e `tests/unit/native_controls.cpp`.
- `README.md`, `VERSION.txt`, `STATUS.md` e `docs/notas/v0.15.1.md`.

### 3. Evidências e decisões

#### Um caminho só

A janela do Recompiler, a linha de comando e o perfil da Recomp Store usam o mesmo passo de instalação. Não existe
troca de edição sem recompilar: ela sempre passa por ele.

#### Como a troca funciona

1. Saves e configurações são **copiados** para o jogo novo. O original continua no lugar.
2. O jogo anterior muda de nome para `Illbleed.old-…` e o novo entra no lugar dele.
3. `mods`, `bugs` e `logs` são **movidos** pelo nome. Não há segunda cópia no disco, qualquer que seja o tamanho.
4. Só depois de tudo dar certo a pasta antiga é apagada. Nela só resta o que o disco e o compilador refazem, mais a
   primeira cópia dos saves e das configurações.

Se um passo falhar, tudo volta na ordem inversa. Se nem a volta for possível, por exemplo com um arquivo preso por outro
programa, nada é apagado, a mensagem diz onde o jogo está e a próxima recompilação o traz de volta. Isso vale também para
as pastas `Illbleed.old-…` deixadas pela 0.15.0 e anteriores.

#### Ponta a ponta com os pacotes públicos

Cada jogo antigo foi instalado com o seu pacote público e recebeu arquivos de jogador: pacote de texturas em subpastas,
nomes com acento e em japonês, gravações do F5, registros, saves e configurações. São 169 itens, comparados byte a byte,
com datas e atributos.

| Teste | Antes (0.15.0 pública) | Agora (0.15.1) |
|---|---|---|
| Recompilar por cima | `mods`, `bugs` e `logs` apagados | nada falta nem muda |
| 0.15.0 → 0.15.1, com os argumentos da Recomp Store | | 169 de 169 iguais |
| 0.14.6 → 0.15.1, pela janela do Recompiler | | 169 de 169 iguais |
| Original → Remastered → Original | | 169 de 169 iguais nas duas trocas |
| Falha forçada na troca de pastas | a pasta `Illbleed` some; o jogo fica em `Illbleed.old-…` | o jogo anterior volta sozinho, 169 de 169 iguais |
| Disco cheio durante a cópia dos saves | não medido | para com erro claro; jogo anterior intacto |
| Save preso por outro programa durante a cópia | não medido | para com erro claro; jogo anterior intacto |
| Pasta `Illbleed.old-…` deixada por uma falha da 0.15.0 | | o jogo volta e é atualizado, 169 de 169 iguais |

- **Sem cópia:** dos 169 itens, 153 (os arquivos das três pastas) continuam sendo o mesmo arquivo no disco depois de
  atualizar.
- **Disco cheio:** usado um save de 400 GB que não ocupa espaço de verdade, maior que o espaço livre.
- **Na tela:** os dois jogos atualizados abriram com o pacote de texturas de teste visível no aviso, no menu e na cena de
  abertura.

### 4. Problemas encontrados e correções

- **O jogo anterior não voltava** quando a troca final falhava. Confirmado com o pacote público da 0.15.0 e corrigido.
  Pior: recompilar de novo depois dessa falha criava um jogo novo sem os saves, que ficavam em `Illbleed.old-…`.
- **`native_controls` dependia do controle ligado ao PC.** O teste agora ignora aparelhos reais. Com um controle virtual
  em uso, o teste antigo falhou 8 de 8 vezes; ligando e desligando, 5 de 8. O novo passou nas 24 rodadas. A mudança fica
  só no teste.

### 5. Testes executados

- `install_package`: 13 situações, entre elas arquivo em uso, falha em cada passo da troca, volta impossível, interrupção
  no meio, pasta `mods` que é um atalho para outro lugar e instalação nova, que não cria pastas a mais.
- `ctest` completo no commit do pacote: 99 de 99, sem teste pulado.

### 6. Riscos e limitações

- **Só as versões novas protegem as pastas.** Um Recompiler da 0.15.0 ou anterior usado por cima ainda apaga as três.
- **O resto da pasta do jogo ainda é substituído.** Ficam só `save`, `mods`, `bugs`, `logs` e as configurações.
- **Os saves são copiados,** então precisam de espaço para uma segunda cópia. São pequenos.
- A tela da própria Recomp Store não foi usada; foram rodados os mesmos comandos dela.
- Continuam sem teste: a campanha inteira, pacote de texturas de jogador, PC fraco e PC sem Visual Studio.

### 7. Dados privados não versionados

Instalações, arquivos de jogador de teste, imagens e registros ficam em `tmp/r151b/`.

### 8. Critérios de saída

- [x] As três pastas ficam em toda reinstalação e troca de edição.
- [x] Sem segunda cópia das pastas grandes, e sem momento em que elas existam só num lugar que será apagado.
- [x] O jogo anterior volta sozinho depois de uma falha.
- [x] Pacote de teste visível depois de atualizar.
- [x] `ctest` completo (99 de 99 em 548 s), pacote e instalações limpas (Visual Studio em 141 s, compilador portátil em 215 s).
- [x] Publicada em 28/12/2026: tag `v0.15.1` em `c5ec296`, 8.557.709 bytes, SHA-256
  `60fca326715d4af22924af774669303218bc6f29521dc33073bb636dd935db32`.

### 9. Próximos passos

Correção 0.15.2: a Recomp Store reteve a 0.15.1 por 4 marcações de antivírus
([relatório](VERSAO-0.15.2-RELATORIO.md)). Depois, IB17.6 a IB17.9.
