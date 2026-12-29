# Pacotes que acompanham o Recompiler

O Git guarda só este arquivo. As subpastas ficam no computador de quem prepara a versão, porque texto do jogo e traduções
dele não entram no repositório ([`LEGAL.md`](../LEGAL.md)). Elas entram só no pacote publicado, em `kit/mods-padrao/`, e o
instalador as copia para `idiomas\` ao lado do `Illbleed.exe`.

## Pacote de idioma (formato 1)

Uma pasta por idioma, com o nome do código dele: `pt-BR`, `es`, `fr`, `ru`, `ja` ou `zh-CN`. O inglês é o do disco e não
tem pacote. Um jogador também pode pôr uma pasta destas em `idiomas\` à mão.

### `idioma.toml`

```toml
formato = 1
idioma = "pt-BR"            # igual ao nome da pasta
jogo = "T46001N V1.002"     # produto e versão do disco
versao = "0.1"
revisado = false            # true só depois que um falante nativo revisar
```

Sem `revisado = true`, o instalador e o menu marcam a tradução como não revisada por falante nativo. Toda tradução feita
por IA começa assim.

### `textos.tsv`

UTF-8, uma mensagem por linha, com três campos separados por TAB: endereço, soma de verificação e tradução. Linhas vazias
e linhas que começam com `#` são ignoradas. **O texto original nunca entra no arquivo**, nem em comentário.

| Campo | Forma |
|---|---|
| Endereço de uma mensagem | `PASTA/ARQUIVO.MEB#12`: a mensagem 12, contada do 0 |
| Endereço em outro arquivo | `PASTA/ARQUIVO@0x1a0+0x20`: 0x20 bytes a partir de 0x1a0 |
| Soma | CRC-32 dos bytes da mensagem no disco, em oito algarismos hexadecimais |
| Tradução | até 8192 bytes; `\n` é quebra de linha, `\\` é a barra, `{8a01}` é um código do jogo em hexadecimal |

O endereço é relativo a `data\files`. O sentido de cada código do jogo será listado na L1.

### O que é recusado

O jogo sempre abre. O motivo de cada recusa vai para `logs\illbleed.log`, sem o texto.

- **O pacote inteiro:** falta um dos dois arquivos, o `idioma.toml` está ilegível, o formato é mais novo que o programa, o
  pacote é de outra edição do jogo ou a pasta tem outro nome. O jogo fica em inglês.
- **Só a linha:** a mensagem não existe no disco, a soma é outra, o endereço se repete ou o texto é inválido. Essa mensagem
  fica em inglês.
