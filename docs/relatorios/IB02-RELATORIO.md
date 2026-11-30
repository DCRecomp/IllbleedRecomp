# IB02 — Extrator e validação da edição USA

O alvo CMake ib-extract recebe a imagem e um diretório de destino novo. A pasta files contém a árvore do disco e manifest.tsv registra caminho relativo, bytes e SHA-256. A publicação do diretório ocorre após fechar os arquivos e o manifesto. Uma saída existente é recusada.

Implementação em tools/extractor, integração no CMakeLists.txt e casos negativos em tests/unit/extract_rejections.py. Os leitores básicos e o SHA-256 portados do Blue Stinger têm proveniência e licença em third_party/README.md e tools/extractor/LICENSE.reference. A região no IP.BIN da edição USA inclui um espaço inicial; o leitor normaliza esse campo antes de comparar a identidade.

## Como reproduzir

Na raiz, configure com `cmake --preset vs -B tmp/ib02-clean`, compile com `cmake --build tmp/ib02-clean --config Release` e execute `ctest --test-dir tmp/ib02-clean -C Release --output-on-failure`. Resultado no Windows x64: smoke e extract_rejections aprovados, zero falhas. O segundo teste cobre faixa ausente, faixa truncada, tentativa de sair do diretório pelo descritor ou ZIP e boot de tamanho correto com hash desconhecido.

Para o CHD deste projeto, no PowerShell:

```powershell
$env:IB_CHDMAN = (Resolve-Path tmp/mame-verify/chdman.exe).Path
& tmp/ib02-clean/tools/extractor/Release/ib-extract.exe 'ISO/Illbleed (USA).chd' game-data
```

Deixe container_input.py junto do executável. Para CHD é necessário chdman no PATH ou em IB_CHDMAN. Python 3 atende ao adaptador de contêineres; 7z também requer 7-Zip no PATH. GDI e CDI são lidos diretamente em C++.

## Evidência de integração

As seis entradas foram o CHD fornecido, o GDI convertido pelo chdman, um CUE/BIN e um CDI v2 construídos a partir das faixas da mesma edição, um ZIP e um 7z com o CHD. Em cada saída, tmp/ib02_compare_outputs.py releu a árvore, os tamanhos e o conteúdo de cada arquivo. Em tmp/ib02_verify_all.py, pycdlib sobre setores da faixa GDI forneceu os hashes de referência, com hashlib independente da implementação C++.

| Resultado | Valor |
|---|---|
| Arquivos por formato | 2.365 |
| Bytes de arquivos por formato | 968.697.997 |
| Divergências de caminho, tamanho ou SHA-256 | 0 |
| SHA-256 do manifesto idêntico nas seis saídas | 3f12f0bd37d9025b274142b34ef992ed97af93285c2fd169113a7cc61c461a12 |

CUE e CDI foram testados com descritores controlados. Rips comerciais alternativos, executáveis modificados e todas as variantes de layout desses formatos não foram ensaiados. A versão implementada reconhece o hash original da edição USA. Imagens, extrações, manifestos com nomes do jogo, logs e testes de integração locais ficaram em ISO/ e tmp/, ignorados pelo Git. O próximo marco é o decodificador SH-4 da IB03.
