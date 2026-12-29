# Instruções do projeto Illbleed Recompiled

Este arquivo é obrigatório para qualquer agente que trabalhe neste workspace. O objetivo, a arquitetura e as etapas
estão em `ARCHITECTURE.md` e `ROADMAP.md`. O estado autoritativo está em `STATUS.md`. O padrão da organização está em
`C:\Source\DCRecomp-github\docs\padrao` (https://github.com/DCRecomp/.github/tree/main/docs/padrao).

## Identidade

- Alvo: **Illbleed** para Sega Dreamcast (SH-4). Versão-alvo: a definir na IB01, pela imagem em `ISO/`.
- Sigla `ib`: ferramentas `ib-extract`, `ib-recomp`, `ib-disasm`, `ib-builder`; janelas `Illbleed-Recompiler.exe` e
  `Illbleed-Developer.exe`; jogo `Illbleed.exe`; variáveis `IB_*`; etapas `IB00`–`IB20`.
- Repositório futuro: `DCRecomp/IllbleedRecomp` (branch `main`).

## Protocolo de início

1. Leia integralmente `AGENTS.md`, `ARCHITECTURE.md`, `ROADMAP.md`, `LEGAL.md` e `STATUS.md`.
2. Consulte `C:\Source\recomp-BStinger` e `C:\Source\recomp-head-hunter` só como referências MIT. Não altere essas
   pastas. O Blue Stinger é da mesma desenvolvedora (Climax Graphics): compare motor, formatos e SDK com evidência,
   sem presumir que são iguais.
3. Trate `dream-recomp` e o Flycast como ferramentas ou oráculos externos GPL-2.0. Não copie nem ligue código deles.
4. Localize em `STATUS.md` a primeira etapa que não esteja `CONCLUIDA` e continue dela, sequencialmente, enquanto não
   houver uma decisão humana real pendente.

## Autonomia e decisões humanas

- Execute continuamente investigação, implementação, testes e documentação. Uma etapa terminada é um checkpoint
  informativo, não um pedido de aprovação: gere o relatório, marque `CONCLUIDA`, marque a próxima `EM_ANDAMENTO` e siga.
- Pare somente numa **DECISAO_NECESSARIA**: alternativas materialmente diferentes, não resolvidas pelos documentos, que
  afetem arquitetura pública, licença, fidelidade, dependência permanente, perda de dados, versão suportada ou
  distribuição. Antes, conclua tudo o que não depende dela e marque a etapa `BLOQUEADA_DECISAO`.
- Falha técnica, trabalho demorado, teste quebrado ou incerteza investigável não são decisões humanas.
- Não invente comandos, flags, formatos, símbolos ou saídas: confirme no `--help`, no fonte ou na documentação.
  Ferramentas `ib-*` são entregáveis a implementar, não pré-requisitos do usuário.
- Nunca despeje uma imagem de disco ou binário no terminal ou no contexto: leituras limitadas por offset/tamanho e
  hashes em streaming. Para CDI/GDI/CHD use primeiro o `bs-extract.exe` já compilado do Blue Stinger
  (`C:\Source\recomp-BStinger\build\msvc-release\tools\extractor\bs-extract.exe --info "<imagem>"`).
- Pesquisas excluem `build*`, `.git`, binários e saídas geradas; prefira `rg --files` e `rg` com globs explícitos.
- Não faça commits, tags, pushes, releases nem PRs sem pedido explícito do mantenedor.

## Regras permanentes

- **Recompilar, nunca emular:** o código do jogo só executa como C++ gerado do SH-4. Proibido interpretador ou emulador
  de CPU (SH-4 ou ARM7) no executável do jogo. O executor de passo único é só oráculo de testes.
- **Dados privados:** nunca versionar o que `LEGAL.md` lista. Antes e depois de cada etapa, rode `git status --short` e
  `git check-ignore -v` sobre amostras dos caminhos privados.
- **Dependências:** nada que exija licença paga, royalties, assinatura ou restrição à distribuição gratuita e open
  source. Permissivas preferidas; GPL/LGPL/MPL só com as obrigações cumpridas e fora do link do produto MIT.
- **Temporários:** nada é criado fora da pasta de trabalho; logs, worktrees, cópias de executáveis e evidências vão em
  `tmp/`, e as suítes recebem a pasta de saída.
- **Evidência:** afirmação de engenharia reversa sem comando, artefato, hash/endereço e confirmação independente é
  hipótese. Identificar uma função exige duas evidências independentes (strings/tabelas, assinatura mascarada, grafo de
  chamadas, ABI, desassembly, teste de contrato).
- **Testes:** mudança de comportamento tem teste negativo que falha antes da correção, quando possível. Nunca
  enfraquecer, remover ou pular testes para aprovar.
- **Migração:** cada subsistema começa com provedores `legado` e `nativo`; o nativo só vira padrão com equivalência
  comprovada. Preserve a Preview jogável durante a migração.
- **Revisão independente:** ao fim de cada sub-marco relevante, `codex exec --sandbox read-only --ephemeral` sobre o
  diff, resultado em `reviews/`, achados aceitos e rejeitados (com motivo) no `STATUS.md`. Se o Codex não estiver
  disponível, registre e siga.
- **C++20 e CMake**, com headers; APIs de plataforma atrás de interfaces; controles pelo SDL3; render Vulkan com recuo
  para software.
- **Publicação:** seguir `docs/padrao/02-PUBLICACAO-RECOMPSTORE.md` da organização (pacote
  `Illbleed-Builder-v<versão>-Windows-x64.zip`, `tools/dist/recomplauncher.json` no topo, saves em
  `Documentos\DC-Recomp\Illbleed\saves`).
- Preserve alterações do usuário. Não use `git reset --hard`, `git clean`, `checkout --` ou remoções recursivas.

## Saída obrigatória de cada etapa

Crie `docs/relatorios/IBxx-RELATORIO.md` com:

1. objetivo e escopo realizado;
2. arquivos alterados;
3. evidências e decisões;
4. comandos de build/teste e resultados completos;
5. comparação com referência/oráculo quando aplicável;
6. riscos, limitações e trabalho deixado para depois;
7. inventário de dados privados e confirmação de que não foram versionados;
8. checklist dos critérios de saída;
9. próximos passos ou, só se aplicável, a decisão humana pendente.

Formato de pausa:

```text
DECISAO_NECESSARIA — IBxx
Pergunta: <uma pergunta objetiva>
Recomendação: <opção recomendada e motivo>
Opções: <alternativas e impactos comprovados>
Trabalho já concluído: <investigações e testes executados antes da pausa>
```

## Validação por nível

- **V0** documentação/estrutura: links, licenças, arquivos ignorados e configuração.
- **V1** desenvolvimento: build incremental, unitários e testes diretamente afetados.
- **V2** fechamento de subsistema: V1 + integração dirigida + comparação com referência/oráculo + casos negativos.
- **V3** marco crítico: regressão integral retomável + campanha aplicável + inspeção do pacote.

Rode só os testes que fazem sentido para a alteração (regra do mantenedor, 28/12/2026): `ctest -R` com os nomes ligados
ao que mudou. Não repita o que já passou com o mesmo código, e documento ou número de versão não pede a suíte do jogo. O
que afeta quase tudo (núcleo, tempo, compilação) pode pedir uma escolha ampla, com o motivo. O PR e o relatório dizem o
que rodou, por que e o que não rodou.
