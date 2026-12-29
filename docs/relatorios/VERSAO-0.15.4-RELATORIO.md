# Versão 0.15.4: 60 quadros por segundo e a versão no menu

**Situação: publicada como pré-lançamento em 28/12/2026.** Base: `main` em `23c637d`, com os PRs 32 e 33.

- **Versão:** [v0.15.4](https://github.com/DCRecomp/IllbleedRecomp/releases/tag/v0.15.4), tag em `d8ff46a`.
- **Pacote:** `Illbleed-Builder-v0.15.4-Windows-x64.zip`, 8.127.453 bytes.
- **SHA-256:** `46216d01b2eb743a976c3b0762c3416a6844617273444c5c46ddc6d7b88c8332`.

### 1. Objetivo e escopo

Levar ao jogador os 60 quadros por segundo ([IB17.6](IB17-RELATORIO.md)) e a [versão no menu principal](VERSAO-NO-MENU-RELATORIO.md).
Ficam fora: resposta a jogadores, a loja e o ROG Ally.

O número segue o `0.<etapa>.<correção>` das versões anteriores: a série 0.15 continua enquanto a IB16 e a IB17 estão abertas.

### 2. Arquivos alterados

Só `VERSION.txt`, `README.md`, `STATUS.md`, este relatório e as notas (`docs/notas/v0.15.4.md`). O código do jogo é o de `23c637d`.

### 3. Decisões

- A tag fica no primeiro commit do PR 34, o do pacote testado, e não na `main`. Ele só muda o número da versão e documentos em relação a `23c637d`. O PR deve entrar com merge commit, para a tag ficar no histórico.
- O pacote usa a mesma receita da 0.15.3. O `LEIA-ME.txt` ganhou linhas sobre os 60 quadros por segundo e a busca de versão nova.

### 4. Testes executados

Só os do pacote, em 28/12/2026, num PC só (Windows 11, Ryzen 7 9700X, RTX 5080). A suíte completa não foi repetida: o código do jogo é o dos PRs já aceitos.

| Teste | Resultado |
|---|---|
| Instalação nova pelo zip, edição Remastered, compilador portátil baixado de verdade em pasta vazia | passou em 456 s |
| 0.15.3 pública instalada com o compilador portátil e atualizada para a 0.15.4, edição Original | passou em 224 s; 89 de 89 itens do jogador iguais (saves, mods, gravações, registros, configurações e controles) |
| Jogo aberto nas duas instalações, até o menu principal | `v0.15.4` no canto de baixo, à direita, visto na janela real; na atualizada, as configurações de antes valeram |
| 60 quadros por segundo | ligados na Remastered (quadros intermediários contados no registro) e desligados na Original |
| Aviso de versão nova | não apareceu, como esperado: o jogo leu v0.15.3 antes da publicação e v0.15.4 cerca de um minuto depois dela |
| `illbleed.log` das duas | sem nome de usuário nem caminho de pasta |
| Conteúdo do zip | sete arquivos de código a mais que na 0.15.3, nenhum a menos; nenhum arquivo do jogo |
| Microsoft Defender, no zip e nos três programas | nada encontrado |
| VirusTotal, no zip | [0 de 65](https://www.virustotal.com/gui/file/46216d01b2eb743a976c3b0762c3416a6844617273444c5c46ddc6d7b88c8332) |
| Zip público baixado de novo | idêntico ao testado, e o digest do GitHub é o mesmo |

As duas instalações rodaram ao mesmo tempo, então os tempos não servem de comparação com outras versões.

### 5. O que não foi testado

- A janela do Recompiler: as instalações usaram o `ib-builder.exe` do pacote pela linha de comando.
- O RecompLauncher de verdade e o ROG Ally.
- O aviso de jogo desatualizado com uma versão publicada mais nova que esta, que ainda não existe.
- Disco em `.gdi` neste pacote (foi usado `.chd`), placas AMD e Intel, PC lento de verdade e Windows 10.
- O jogo do começo ao fim e os chefes a 60 quadros por segundo.

### 6. Reversão

Tirar a versão do ar deixa a 0.15.3 como a mais nova. Instalar a 0.15.3 por cima da 0.15.4 não foi testado.
