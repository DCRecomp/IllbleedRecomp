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
| Endereço em arquivo com seções | `AMAZON/ME_HREG.MEB#1.12`: seção 1, mensagem 12 |
| Endereço de uma legenda de cena | `PASTA/ARQUIVO.EVE#12`: a mensagem 12 do bloco inglês (o terceiro) |
| Endereço em outro arquivo | `PASTA/ARQUIVO@0x1a0+0x20`: 0x20 bytes a partir de 0x1a0 |
| Soma | CRC-32 dos bytes da mensagem no disco, em oito algarismos hexadecimais |
| Tradução | até 8192 bytes; `\n` é quebra de linha, `\\` é a barra, `{8a01}` é um código do jogo em hexadecimal |

O endereço é relativo a `data\files`. `ib-medir-textos enderecos <data\files>` lista os endereços com a soma e o tamanho, sem
mostrar o texto. O jogo aplica endereços `@` apenas aos 15 trechos fixos reconhecidos de `1ST_READ.BIN` da edição americana.
Nesses trechos, use letras de `A` a `Z` e espaços. Os avisos da câmera também aceitam algarismos. Deixe um byte livre para
o terminador.

Códigos que um texto pode ter. Os argumentos vêm nas mesmas chaves, em hexadecimal:

| Código | Argumentos | Efeito |
|---|---|---|
| `{82}` ou `\n` | | quebra de linha |
| `{83nn}` | altura | quebra de linha com altura própria |
| `{84}` | | limpa a página |
| `{81}` | | espera o botão |
| `{85xxyy}` | largura, altura | escala, em % |
| `{86aabb}` | avanço, altura | distância entre letras e entre linhas; o normal é 30 e 38 |
| `{8f}` | | letra de meia largura, com avanço 15; use com letras latinas e cirílicas |
| `{87oorrggbb}` | opacidade, vermelho, verde, azul | cor, em % |
| `{88nn}` | número | cor pronta |
| `{89nn}` | quadros | atraso entre letras |
| `{8ann}` | 0 a 3 | jeito de a letra aparecer |
| `{8c}` | | o jogo põe um nome aqui; mantenha a mesma quantidade do original |
| `{8exxyy}` | 2 bytes nos registros USA | significado ainda em investigação |
| `{90}` | | sem centralizar, em 70, 132 |

`{80}`, `{8b}` e `{8d}` são do programa e não entram no texto.

### `letras.bin` e `LICENCA-LETRAS.txt`

Só são precisos quando o texto usa letras que o jogo não tem. São feitos por:

```
python tools/idiomas/fazer_letras.py <pasta do pacote> --latina NotoSans-CondensedSemiBold.ttf [--ideogramas NotoSansJP-Bold.otf]
```

Formato: `IBLETRAS`, a quantidade de letras (4 bytes) e, para cada letra, o código Unicode (4 bytes) e 16x32 pontos de 4 bits.
0 é transparente, e de 1 (contorno preto) a 15 (branco) é a letra. Acentos têm o código do sinal combinante; o de maiúscula
tem também o bit mais alto. O pacote nunca leva desenho do jogo: a letra acentuada é montada na memória com a letra do disco
do jogador. Fontes e licença: [`third_party/fonts/noto`](../third_party/fonts/noto/README.md).

### Limites e medidor

`ib-medir-textos medir <data\files> <pasta do pacote>` confere tudo sem abrir o jogo: largura e altura contra a maior mensagem
original da mesma tela, 224 letras por página, o tamanho de cada arquivo e as 16 páginas da fonte. Rode antes de publicar.
Nas mensagens com `{8c}`, ele usa o nome mais comprido.

### O que é recusado

O jogo sempre abre. O motivo de cada recusa vai para `logs\illbleed.log`, sem o texto.

- **O pacote inteiro:** falta um dos dois arquivos, o `idioma.toml` está ilegível, o formato é mais novo que o programa, o
  pacote é de outra edição do jogo ou a pasta tem outro nome. O jogo fica em inglês.
- **Só a linha:** a mensagem não existe no disco, a soma é outra, o endereço se repete, o texto é inválido, falta uma letra, um
  código não serve ou um nome inserido passa de 64 bytes. Essa mensagem fica em inglês.
- **Só o arquivo:** as mensagens dele não cabem no espaço que o jogo reserva, mesmo repartindo trechos repetidos. As mensagens
  desse arquivo ficam em inglês.
