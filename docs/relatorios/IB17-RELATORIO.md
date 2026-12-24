# IB17: edições Original e Remastered

**Situação: em andamento.** A etapa sai em PRs pequenos, um por subetapa do
[plano até a partida](../planos/PLANO-ATE-A-PARTIDA.md).

| Subetapa | Situação |
|---|---|
| IB17.0 Perfil da edição | feita (24/12/2026) |
| IB17.1 Escolha no instalador | feita (24/12/2026) |
| IB17.2 Linha PC SETTINGS na tela OPTIONS | pendente |
| IB17.3 Imagem larga | pendente |
| IB17.4 Suavização, filtro, sombra e níveis | pendente |
| IB17.5 Texturas em alta definição | pendente |
| IB17.6 60 imagens por segundo nas duas edições | pendente |
| IB17.7 Câmera e controles modernos | pendente |
| IB17.8 Filmes, músicas e legendas | pendente |
| IB17.9 Estabilização | pendente |

## IB17.0: perfil da edição

### 1. Objetivo e escopo

Um só jogo com dois perfis. A edição escolhe com que configurações o jogo começa. Ela nunca muda regras, saves ou uma
configuração que o jogador já tem.

- A Original começa como sempre foi: 640x480, uma vez a resolução do Dreamcast.
- A Remastered começa com o dobro da resolução e janela de 1280x960. As próximas subetapas ligam mais coisas nela.
- Uma instalação de antes das edições vale como Original.

### 2. Arquivos alterados

- `native/.../game_settings.*`: `Edition`, `Installation` (o `instalacao.toml`), `GameSettings::defaults` e
  `usePictureOf`.
- `builder/builder_core.*`: `installationFor` decide o que a instalação nova guarda. `builder/main_cli.cpp`:
  `--edicao original|remastered`.
- `app/illbleed_main.cpp`: lê a edição ao abrir. `app/settings_menu.*`: linha "Usar os padrões da Original" ou "da
  Remastered" na página Vídeo.
- `tests/unit/builder_choices.cpp` (`builder_choices`) e `tests/unit/game_settings.cpp`.

### 3. Evidências e decisões

- **Trocar de edição não mexe no que é do jogador.** O jogo grava todas as configurações no primeiro uso. Por isso, instalar
  a Remastered sobre uma Original já usada mantém a imagem que estava. A linha nova do menu aplica a imagem da edição
  quando o jogador quer, sem tocar em volume, controles, modo de tela ou renderizador.
- **O que não foi escolhido fica.** Atualizar sem dizer a edição mantém a que estava. Trocar o lugar dos saves mantém a
  edição, e o contrário também.
- **Valor desconhecido** no `instalacao.toml` vira Original, com aviso.

### 4. Comandos e resultados

```
ctest builder_choices  -> instalação nova, antiga (sem edição), troca de edição e de lugar dos saves
ctest game_settings    -> ida e volta do arquivo, padrões das duas edições, valor desconhecido, linha do menu
```

### 5. Comparação com a referência

O Blue Stinger tem as duas edições no mesmo programa, com padrões diferentes. A ideia é a mesma. O código é novo.

### 6. Riscos e limitações

- Quem troca de edição sobre uma instalação usada precisa da linha do menu para ver a imagem nova.

### 7. Dados privados não versionados

Nenhum novo.

### 8. Critérios de saída

- [x] Trocar de edição preserva saves e configurações.

### 9. Próximos passos

IB17.1: escolha da edição no instalador e na Recomp Store.

## IB17.1: escolha no instalador

### 1. Objetivo e escopo

Escolher a edição ao instalar: na janela do instalador, pela linha de comando e pela Recomp Store. A escolha do idioma, que
o plano põe junto, fica para a IB17-L, porque ainda não há outro idioma para escolher.

### 2. Arquivos alterados

- `builder/main_gui.cpp`: lista "Edição" abaixo da pasta de instalação.
- `builder/builder_core.cpp`: compila com caminhos relativos, para o link funcionar numa pasta com acento.
- `tools/dist/recomplauncher.json`: opção "Remastered edition" (desligada). Sem ela, a Store instala a Original.

### 3. Evidências e decisões

- **A lista mostra o que a pasta já tem.** Ao escolher uma pasta com o jogo instalado, a lista vai para a edição dele.
  Uma instalação de antes das edições aparece como Original.
- **Pasta com acento.** O link falhava com o Visual Studio (LNK1181) quando o caminho tinha letras como ç ou ã. O defeito já
  existia nas versões publicadas. Apareceu porque as pastas de teste se chamavam "Edição Original" e "Edição Remastered".
- **A Original é a escolha inicial** numa pasta nova, porque é o jogo como sempre foi.

### 4. Comandos e resultados

Do zip do pacote, com o jogo em pastas com acento e espaço:

| Instalação | Resultado | Tempo |
|---|---|---|
| Original, pasta nova | instalada e conferida | 434 s |
| Remastered, pasta nova | instalada e conferida | 429 s |
| Remastered sobre a Original | trocou a edição; save e volume do jogador mantidos | 1334 s |
| Atualização sem dizer a edição | continuou Remastered; save e volume mantidos | 529 s |

Os tempos foram medidos com outros programas pesados no mesmo PC.

### 5. Comparação com a referência

O instalador do Blue Stinger também mostra as duas edições. O código é novo.

### 6. Riscos e limitações

- A opção da Recomp Store foi conferida no arquivo e com os mesmos argumentos na linha de comando. A tela da própria Store
  não foi aberta.

### 7. Dados privados não versionados

As instalações de teste ficam em `tmp/`.

### 8. Critérios de saída

- [x] Instalação limpa das duas edições a partir do zip.
- [ ] Idioma no instalador: IB17-L.

### 9. Próximos passos

IB17.2: linha PC SETTINGS na tela OPTIONS.
