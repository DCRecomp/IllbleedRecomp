# IB15: remoção do legado do produto

**Situação: `EM_ANDAMENTO`.** A etapa sai em PRs pequenos, um por subetapa do
[plano até a partida](../planos/PLANO-ATE-A-PARTIDA.md). Este relatório cresce a cada um.

| Subetapa | Situação |
|---|---|
| IB15.1 Referências com relógio fixo | feita (24/12/2026) |
| IB15.2 Trechos interpretados viram C++ gerado na instalação | próxima |
| IB15.3 a IB15.6 | a fazer |

**O que ainda falta no jogo:** nada foi removido do produto na IB15.1. O `Illbleed.exe` continua com os
interpretadores do SH-4 e do ARM7 até a IB15.2 e a IB15.3.

## IB15.1: referências com relógio fixo

### 1. Objetivo e escopo

Ter uma medida exata do jogo antes de tirar qualquer peça. Cada corte seguinte precisa dar o mesmo jogo, ou explicar
a diferença. O escopo é só teste: nenhum arquivo do produto mudou.

### 2. Arquivos alterados

- `tests/integration/ib15_refs.cpp`: a ferramenta, com os modos `capture`, `check` e `repeat`.
- `tests/integration/CMakeLists.txt`: os testes `ib15_references_repeat` e `ib15_references`, e a opção
  `IB_US_IB15_REFS`.
- `docs/planos/PLANO-ATE-A-PARTIDA.md`: a pendência P1 foi resolvida pelo mantenedor.
- `STATUS.md` e este relatório.

### 3. Evidências e decisões

- O jogo inicia pelo disco, com o relógio do console fixo, e segue o roteiro da IB06 por 2400 campos.
- A cada 60 campos, a ferramenta grava uma linha com: imagem exibida, RAM principal, som acumulado, vozes, ordem das
  interrupções e setores lidos. São 40 linhas.
- A ordem das interrupções não inclui o ciclo exato. O ciclo é uma estimativa que a IB15.5b pode mudar.
- O arquivo de referência vem dos dados do disco. Ele fica fora do repositório e é informado por `IB_US_IB15_REFS`.
- `repeat` não precisa do arquivo: duas partidas têm de ser iguais. Caso negativo: com os comandos do roteiro uma
  leitura do controle mais tarde, a diferença tem de ser detectada, e só a partir do primeiro comando.

### 4. Comandos e resultados

```
ib15_refs capture config/ib06_route_us.txt <gdi> <flash> 2400 60 <arquivo>  -> 40 linhas em 42 s
ctest -j 5 -E "<GPU>|builder_install"   -> 54 de 54
ctest -R builder_install                -> 1 de 1
ctest -R "<GPU>"                        -> 6 de 6
```

Total: 61 testes em Release (MSVC), com os dados privados configurados.

### 5. Comparação com a referência

As 40 linhas são iguais, em todos os campos, às que o trabalho local do mantenedor tinha capturado antes das versões
0.14.4 a 0.14.6. As correções dessas versões não mudaram o jogo neste roteiro.

### 6. Riscos e limitações

- O roteiro cobre o início do jogo e cerca de 40 segundos. Ele não prova o resto da campanha.
- A memória de vídeo não entra na linha, só a imagem exibida. A IB15.2 compara a memória de vídeo em teste próprio.
- A captura usa o desenho por software. O Vulkan tem os testes próprios.
- A revisão automática pelo Codex não está disponível nesta conta. A revisão foi própria.

### 7. Dados privados não versionados

O arquivo de referência, o GDI, a flash e o C++ gerado ficam em `tmp/`, ignorado pelo Git.

### 8. Critérios de saída

- [x] Duas capturas iguais (`ib15_references_repeat` e `ib15_references`).
- [x] Teste no CTest, com caso negativo.
- [x] Suíte completa sem falha.

### 9. Próximos passos

IB15.2: o início do disco (IP.BIN), as duas rotinas copiadas para a RAM e o driver de som passam a ser C++ gerado na
instalação. A mesma referência tem de sair igual, com zero instrução interpretada.
