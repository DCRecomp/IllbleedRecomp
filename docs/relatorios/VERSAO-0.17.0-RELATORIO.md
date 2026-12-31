# Versão 0.17.0 — Português do Brasil

- Base da L3: merge do [PR 41](https://github.com/DCRecomp/IllbleedRecomp/pull/41), `6f0efcd01b02576c727277b5406979326f355366`.
- Commit do kit e da tag: `7bdd3134d67ea9af2a90662e230a596961df0ba9`.
- Pacote: `Illbleed-Builder-v0.17.0-Windows-x64.zip`, 8.144.676 bytes, SHA-256 `482af24be145617b316de8d1ea50b75311c1260230e1f32132e3e2e5a2541579`.

Compilei em Release os alvos `Illbleed-Recompiler`, `ib-builder` e `ib-recomp` com MSVC x64 e runtime estático. O kit contém código do commit do pacote. O `chdman.exe` vem do ZIP 0.15.5 verificado. O jogo é gerado pelo Builder no computador do jogador a partir do próprio disco.

O ZIP de distribuição contém os quatro arquivos em `kit/mods-padrao/pt-BR/`, byte a byte iguais ao pacote local aprovado, cujo SHA-256 é `83405fe50a1eaa198df725b641e2c23e0974cd4795332c4373ca8f4498ea0a4e`. São 479 entradas MEB, 57 EVE e 15 de trechos fixos. O manifesto marca `revisado = false` e a licença SIL OFL 1.1 acompanha as letras de Noto Sans. O Builder instala esse pacote em `idiomas/pt-BR/`.

A conferência de publicação verificou a integridade do ZIP, o `recomplauncher.json` na raiz contra o esquema, os arquivos permitidos, o manifesto PT-BR, a licença e a versão dos três programas. O ZIP traz código do kit e os arquivos de tradução. Dados extraídos do jogo, áudio, saves, capturas e insumos privados ficam fora da distribuição.

As evidências de jogo são as do [relatório da L3](IB17-L3-PTBR.md). Nesta rodada a validação ficou no pacote de distribuição. A suíte, as rotas, a instalação completa e o RecompLauncher em execução ficaram fora da rodada. A revisão por falante nativo e a cobertura visual abrangente continuam pendentes. Textos em imagens pertencem à L4.
