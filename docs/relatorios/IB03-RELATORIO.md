# IB03 — Decodificação e semântica SH-4

O decodificador C++20 está integrado em translator/sh4. A execução de passo único é compilada exclusivamente no alvo de teste com dados sintéticos. A origem MIT dos arquivos está em third_party/README.md e translator/sh4/LICENSE.reference.

## Validação

O comando `cmake --build tmp/ib02-clean --config Release` compilou no Windows x64. O comando `ctest --test-dir tmp/ib02-clean -C Release --output-on-failure` aprovou os quatro testes. O teste de semântica cobre memória, aritmética, desvios com instrução no slot de atraso, bancos de registradores, exceções e operações de ponto flutuante.

O script local `python tmp/ib03_compare.py` executou o binário de comparação compilado com o decodificador atual e usou como referência a saída SLEIGH/Ghidra preservada em analysis/hh03/sleigh_truth2.txt do Head Hunter. Comparou validade e mnemônico para todas as 65.536 palavras. Houve 65.485 correspondências, 50 codificações de extensões SH-4A excluídas no SH7091 e uma divergência em 0xFFFD. Nesse caso, o SLEIGH emite FSCA com um campo de registrador reservado, enquanto o decodificador rejeita a palavra. Os testes exercitam as codificações rejeitadas. Nenhuma outra divergência foi observada. A comparação independente cobre decodificação. Os efeitos de execução são verificados pela suíte sintética, sem comparação diferencial de estados em hardware ou emulador.

Os scripts e o executável de comparação estão em tmp/, ignorado pelo Git. A validação utilizou palavras de instrução e estados sintéticos.
