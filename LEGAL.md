# Política legal e de dados

Este projeto transforma a cópia do disco de **Illbleed** fornecida pelo próprio usuário em um executável nativo. Não
contém o jogo e não é afiliado aos detentores dos direitos.

## Nunca versionar

- CDI, GDI, CHD, ISO, BIN/CUE, faixas brutas ou setores do disco;
- BIOS, flash, SDK, headers, bibliotecas ou código-fonte da Sega;
- executáveis, assets, áudio, vídeo, modelos ou texturas extraídos;
- texto do jogo, inclusive transcrições e traduções de falas e legendas (`mods-padrao/*/` fica fora do repositório;
  entra só no pacote publicado);
- `icone-local/`: ícone feito da arte da cópia do próprio usuário. Vale só para builds locais; a distribuição
  publicável leva um desenho original de `app/res/`;
- `game-data/`, `generated/`, `analysis/`, `snapshots/`, `reviews/`, `campanhas/`, saves e dumps;
- trechos de pseudocódigo ou relatórios que reproduzam quantidade substancial de código proprietário.

Configurações versionadas (`config/`) podem conter somente metadados necessários: produto, versão, região, tamanhos,
hashes, endereços, nomes simbólicos inferidos e contratos descritos em linguagem própria.

## Licenças e referências

- O projeto é MIT (`LICENSE`).
- Código genérico do Blue Stinger Recompiled e do Head Hunter Recompiled (MIT) pode ser portado, mantendo autoria,
  avisos e a origem registrada por arquivo em `third_party/README.md`.
- Flycast e dream-recomp são GPL-2.0: só processos ou ferramentas externas de comparação. Não copiar, adaptar nem
  ligar o código deles ao produto.
- Projetos sem licença confirmada servem apenas como documentação de comportamento; nenhum código é copiado.
- Nenhuma dependência pode exigir licença paga, royalties, assinatura ou restrição incompatível com distribuição
  pública, gratuita e open source. Conferir também patentes (codecs), marcas e ativos.
- Toda nova dependência entra por `third_party/` com versão, origem, licença e justificativa registradas.

Qualquer dúvida de compatibilidade de licença bloqueia a incorporação até revisão humana.

"Illbleed" e "Dreamcast" são marcas dos seus titulares. O projeto não é afiliado a eles.
