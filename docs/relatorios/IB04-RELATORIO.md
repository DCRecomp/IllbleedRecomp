# IB04 — Conversão do executável de Illbleed USA para C++20

**Concluída em 28/11/2026 para o executável principal da edição USA.** A imagem
`1ST_READ.BIN` de 1.390.308 bytes produziu 85 unidades de tradução e um
despachante em C++20. O MSVC compilou todas em Release x64. O executável de
validação vincula a biblioteca completa e executa os blocos selecionados pelo
endereço do jogo. O decodificador e o executor de passo único pertencem às
ferramentas de desenvolvimento.

## Origem e reprodução

A extração da IB02 identifica a edição T46001N V1.002. O script confere o tamanho
e o SHA-256 da mesma cópia que envia ao gerador. O SHA-256 começa em
`af9686e1` e está integralmente registrado em `config/illbleed_us.toml`.
Uma alteração de um bit no último byte impediu a publicação da saída. A geração
repetida em outro diretório produziu os mesmos 89 arquivos, byte a byte.

Na raiz do repositório, estes comandos reproduzem a conversão em uma pasta nova.
O exemplo usa a extração local da IB02. As capturas de validação são opcionais
para quem só precisa compilar.

```powershell
cmake --preset vs -B tmp/ib04-local
cmake --build tmp/ib04-local --config Release --target ib-recomp
$imagem = 'tmp/ib02-native-chd/files/1ST_READ.BIN'
$gerador = 'tmp/ib04-local/translator/sh4/Release/ib-recomp.exe'
python tools/recompile_us.py $imagem $gerador generated/us-local
cmake -S . -B tmp/ib04-local "-DIB_GENERATED_DIR:PATH=$((Resolve-Path generated/us-local).Path)"
cmake --build tmp/ib04-local --config Release --target ib_game_image
```

## Cobertura estática

O gerador percorre toda a imagem, que intercala código, constantes e tabelas.
Cada endereço alinhado tem um ponto de entrada compilado ou um diagnóstico
explícito. A classificação descreve o conteúdo que se obteria ao entrar naquele
endereço. Determinar quais desses endereços a campanha realmente visita exige
observação durante a execução.

| Classificação | Posições de 16 bits |
|---|---:|
| Operação traduzida, incluindo transferências com slot válido | 554.504 |
| Codificação ilegal no decodificador SH-4 | 136.057 |
| Transferência com slot ausente ou ilegal | 4.593 |
| Total da imagem | 695.154 |

Entre as operações traduzidas há 22.388 posições de transferência com destino
calculado durante a execução, incluindo retornos. `dynamic.tsv` registra o
deslocamento de cada posição e sua operação. O despacho aceita qualquer endereço
alinhado da imagem e preserva o endereço usado pelo jogo para chamadas, retornos
e acessos relativos ao PC. Um endereço fora da imagem retorna ao host.
`coverage.txt` guarda as contagens. Dados que por coincidência decodificam
como instrução também entram nessas contagens.

## Validação V2

- O produto vinculado percorreu cinco trajetos com capturas independentes do
  Flycast. Todos os 59 campos de registradores e os 16 MiB de RAM coincidiram em
  cada comparação. O trajeto mais longo começa em `0xAC010000` e termina em
  `0x8C02E398`. Os testes também verificam a leitura e a escrita esperadas no CCR.
- O teste sintético `sh4_image` passa por duas unidades de tradução por meio
  de um ponteiro lido da memória. Verifica a instrução após o salto na fronteira,
  o endereço de retorno, a tomada do desvio antes de alterar T, as duas janelas
  de RAM e a pausa dentro de um bloco. Verifica também produtos acumulados,
  redirecionamento de trap, trap sem tratador, destinos ímpares e slots inválidos.
  Os testes pré-existentes de tabelas e de comparação com o executor continuam ativos.
- Uma imagem sintética com as 65.536 codificações, cada uma seguida de NOP,
  passou pela geração. Houve 6.535 codificações ilegais. A classificação da IB03
  e o manual SH-4 são as referências para as instruções. O tratamento de
  acumulação saturada segue as seções 9.54 e 9.55 do
  [manual Renesas](https://www.renesas.com/en/document/mas/sh-4-software-manual?language=en).
- `cmake --build tmp/ib04-us-entry/build --config Release --parallel 8` compilou
  a configuração com imagem e capturas. Após acrescentar o teste sintético,
  `cmake --build tmp/ib04-us-entry/build --config Release --target ib_sh4_image_tests`
  compilou o novo alvo. A regressão final
  `ctest --test-dir tmp/ib04-us-entry/build -C Release --output-on-failure`
  aprovou **34 de 34**. O log integral está em `tmp/ib04-final-ctest.log`.

## Implementação, revisão e dados locais

O compilador integral está em `translator/sh4/src/recomp.cpp`. Ele compartilha
o emissor de operações com o tradutor de fluxo em `aot_emit.*`. O contrato do
despacho e a aritmética de acumulação ficam em `sh4/image.hpp` e `sh4/mac.hpp`.
O script `tools/recompile_us.py` valida a edição antes de publicar a saída. O
CMake da raiz consome essa saída por `IB_GENERATED_DIR`. Os testes ficam em
`tests/integration` e `tests/unit/sh4_image*`.

Os quatro achados da revisão independente em `reviews/ib04-complete-image.md`
foram aceitos. A configuração registra os testes integrais mesmo quando o
binário da extração está ausente e o C++ já existe. O tratador de trap determina
o próximo PC. O host pode parar antes de uma instrução sequencial no meio da
página. O relatório de cobertura só recebe o nome definitivo após a gravação,
e a conversão da edição USA publica o diretório completo por renomeação.

Imagem, extração, C++ derivado, relatório de endereços, executável de validação
e capturas permanecem nas pastas privadas ignoradas. A checagem do índice Git
encontrou zero arquivos dessas pastas. As referências MIT foram consultadas em
modo de leitura.

## Limite da entrega e IB05

A compilação cobre a imagem estática de `1ST_READ.BIN`. As cinco comparações
demonstram equivalência nos trajetos descritos. Execução de código carregado ou
modificado posteriormente, serviços externos à imagem e dispositivos dependem
do host. O primeiro quadro e a campanha ainda aguardam validação. Na IB05,
o ponto de partida é o último estado comparado em `0x8C02E398`.

