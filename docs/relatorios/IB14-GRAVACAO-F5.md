# Gravação de diagnóstico no jogo (F5), versão 0.14.5

## Pedido

Três jogadores relataram imagem e som travando (200722, 189225 e 175783), e o problema não se repete no PC de
desenvolvimento. A gravação deixa o próprio jogador registrar o momento do problema, como já existe no Blue Stinger.

## Como o jogador usa

1. Quando o problema aparecer, aperte **F5**. Um aviso com um ponto vermelho, no alto da janela, mostra que o jogo está gravando.
2. Jogue mais alguns segundos, com o problema acontecendo.
3. Aperte **F5** de novo. O aviso mostra a pasta em que o relatório foi salvo.
4. Envie os arquivos dessa pasta: `<jogo>\bugs\bug-<número>\`.

Os 10 segundos anteriores ao F5 também entram. A gravação termina sozinha depois de cerca de 10 minutos, e também é
salva se o jogo for fechado ou parar com erro. Nada é enviado pela internet.

## O que é gravado

| Arquivo | Conteúdo |
|---|---|
| `relatorio.txt` | Resumo do ritmo, para onde foi o tempo dos quadros lentos, piores momentos, som, versão do jogo e do Windows, processador, memória, placa e driver, monitor, energia, configurações, lugar do jogo e últimos erros |
| `quadros.tsv` | Uma linha por quadro: emulação, som, espera do render, disco, janela, fila de som, faltas de som e controle |
| `captura.bmp` | A imagem do jogo no fim da gravação, com até 640 pontos de largura |

Uma cópia do texto fica em `logs\gravacao-f5.log`.

**Privacidade.** O nome do usuário e o do PC são trocados, e a pasta do jogo aparece como `<jogo>`. O relatório não
leva arquivos do disco nem memória do jogo. Do jogo entram só a captura e o número do último setor lido.

## Como funciona

- `native/diagnostic_recording.*`: histórico, relatório, tabela e gravação em disco, sem código de janela.
- `app/bug_recorder.*`: tecla, aviso, dados do PC e contadores do laço principal.
- O aviso é uma janela pequena sobre o jogo. Ele não aparece na captura e deixa os cliques passarem.
- A pasta é escrita com um nome temporário e renomeada no fim: ela aparece completa ou não aparece.
- O tempo com o menu aberto é marcado e não conta como quadro lento.

## Testes

- `diagnostic_recording`: valores calculados à mão para histórico, limite, pausa, resumo, tabela, imagem, falha de
  escrita e privacidade. 17 defeitos colocados de propósito foram todos detectados.
- `ctest` completo com o disco: 58 de 58.
- No jogo: aviso visível em janela, com o menu aberto e em tela cheia; salvar ao apertar F5 e ao fechar o jogo; erro
  mostrado quando a pasta não pode ser escrita; nenhum nome de usuário ou de PC nos arquivos.
- **Custo:** cerca de 0 µs por quadro na mediana. Em 99% dos quadros fica abaixo de 0,09 ms sem gravar e de 0,37 ms
  gravando. O quadro em que o F5 é apertado levou até 7 ms a mais.

## Não verificado

- Outros PCs e placas de vídeo, e o texto do aviso num Windows em inglês.
- O fim automático depois de 10 minutos só foi testado no teste de unidade.
- Se a Recomp Store anexa `logs\gravacao-f5.log` ao relato do jogador.
