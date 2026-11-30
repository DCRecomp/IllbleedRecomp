# IB01 — Identificação preliminar

Em 25/11/2026 a leitura local do CHD v5 encontrou três faixas (dados, áudio, dados). SHA-256 da imagem: C83B1CCD34A87EA7E9A72B5013F157231193621EBF17A8E04C514AD95E998E13.

O bs-extract disponível recusou CHD. Para análise local foi compilada libchdr em tmp/. O script tmp/ib01_probe.py leu o IP.BIN e percorreu o diretório ISO 9660 da terceira faixa para identificar o arquivo de boot.

| Campo | Valor |
|---|---|
| Título | ILLBLEED |
| Produto, versão, região | T46001N, V1.002, U |
| Data no cabeçalho | 20010321 |
| Boot | 1ST_READ.BIN |
| Tamanho | 1.390.308 bytes |
| SHA-256 do boot | af9686e11df9efc02bcf97b7e5e744a4d981cfebdab7e1fe8a0281396461cee7 |

A comparação recursiva (python tmp/ib01_compare.py) encontrou os mesmos 2.365 caminhos de arquivo e tamanhos pelo leitor direto dos registros ISO 9660 e pelo pycdlib 1.22.0. O pycdlib extraiu o executável com o SHA-256 registrado acima. Ambos usaram libchdr para descompactar setores. O chdman do MAME 0.289 verificou a imagem inteira com `chdman verify -i "ISO/Illbleed (USA).chd"`. Retornou 0 e confirmou os SHA-1 dos dados descomprimidos e do conjunto. Log local em `tmp/ib01-chd-verify.log`. Permanecem pendentes o inventário dos formatos e a análise de carregamento.



### Inventário e carga

Inventário por extensão da árvore ISO 9660 (2.365 arquivos): PMC 671, AFS 669, EVE 581, NT 101, CGM 88, NJ 79, ADX 57, SPC 36, MEB 33, BGM 13, DAT 10, PVR 8, OSB 7, TXT 3 e um de cada tipo BIN, CR, SFD, MLT, DRV, PVP, NTJ, NTE e KND. O SFD começa por um cabeçalho MPEG Program Stream. A amostra ADX contém o marcador 0x8000. O executável contém as strings Sofdec (offset decimal 1322073), ADX (587257) e Katana (1324128). O campo de periféricos 0799A10 tem o bit Windows CE desativado. Comandos locais: python tmp/ib01_inventory.py e python tmp/ib01_load.py.

O boot apresenta instruções SH-4 e referências absolutas coerentes diretamente no arquivo do disco. A base 0x8C010000 é referenciada pelo bootstrap no offset 0x5938 do IP.BIN e coloca o fim do arquivo a 28 bytes do endereço 0x8C163700 presente em seu pool de constantes. A configuração do Blue Stinger também usa essa base e Katana, mas seu boot tem outro tamanho e hash. O ponto de entrada exato da execução ainda requer rastrear a transferência de controle. O endereço lido em IP.BIN+0x5938 é usado para inspecionar memória e por si só não demonstra um salto. Nenhum ponto de entrada foi fixado na configuração.

### Confirmação dinâmica da entrada

O comando local `python tmp/ib01_oracle.py` abriu uma cópia isolada do Flycast com o CHD do usuário, BIOS HLE e interpretador de referência. Após o carregamento, o PC estava em 0xAC008300 no IP.BIN. O depurador parou no início do executável com PC igual a 0xAC010000. Após restaurar a instrução do breakpoint, a comparação em memória dos 1.390.308 bytes com o arquivo retornou igualdade integral. SHA-256 em RAM: af9686e11df9efc02bcf97b7e5e744a4d981cfebdab7e1fe8a0281396461cee7. O arquivo desta edição pode ser usado diretamente. A base 0x8C010000 e a entrada observada 0xAC010000 apontam para a mesma RAM pelos segmentos cacheado e não cacheado do SH-4. O endereço do salto usado no oráculo do Blue Stinger não corresponde a código no IP.BIN de Illbleed.

Critério de saída satisfeito: identidade conferida por dois leitores ISO, integridade do CHD confirmada pelo chdman e versão registrada. O teste cobre a entrada do executável no oráculo, sem avaliar a execução de código recompilado. Ferramentas temporárias, configurações locais do oráculo e dados de disco permanecem em caminhos ignorados.
