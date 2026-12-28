# Versão 0.15.2: menos alarme falso de antivírus

**Situação: preparada, não publicada.** Base: `main` em `36ff42c`, com o PR 27. Testes feitos em 28/12/2026, num PC só
(Windows 11, Ryzen 7 9700X, RTX 5080).

### 1. Objetivo e escopo

A Recomp Store reteve a 0.15.1 por 4 marcações no VirusTotal; o limite dela é 3. Esta versão corrige o que os nossos
programas tinham de fora do comum: não diziam quem eram e baixavam o compilador por uma função antiga do Windows. O jogo
em si não muda. Ficam fora: assinatura digital (depende do dono), 60 imagens por segundo (IB17.6), idiomas e a IB18.

Nada foi feito para esconder comportamento: sem compactar ou embaralhar programas, sem senha no zip, sem mexer em bytes
só para mudar o SHA-256.

### 2. Arquivos alterados

- `app/res/` (novos): ícone próprio, desenhado por `tools/dev/make_icon.py`, manifesto e dados de versão.
- `cmake/ib_windows_program.cmake` (novo): põe identidade e proteções do Windows nos programas.
- `builder/https_download.hpp` e `.cpp` (novos): o download, com WinHTTP.
- `builder/portable_compiler.*`, `builder/builder_core.cpp`, `builder/main_gui.cpp`: usam o download novo; Cancelar vale
  também durante ele.
- `app/illbleed_main.cpp` e `app/campaign_window.cpp`: o ícone nas janelas do jogo.
- `tests/unit/portable_download.cpp` e `tests/unit/program_identity.cpp` (novos).
- `VERSION.txt`, `STATUS.md`, relatório e notas da 0.15.1, `docs/LICENCAS.md`, `docs/notas/v0.15.2.md`.

### 3. Evidências e decisões

#### Identidade dos programas

`Illbleed-Recompiler.exe`, `ib-builder.exe`, `ib-recomp.exe` e o `Illbleed.exe` feito no PC do jogador agora têm nome do
produto, descrição, versão, autor (DCRecomp), ícone e manifesto. A versão vem só de `VERSION.txt`. O manifesto pede
usuário comum (`asInvoker`) e declara Windows 10 e 11. Não mexe na escala da tela, para a janela continuar igual. O
`chdman.exe` é de terceiros e não foi tocado.

#### Download do compilador portátil

- WinHTTP no lugar de `URLDownloadToFileW`; a biblioteca `urlmon` saiu.
- Só HTTPS, com TLS 1.2 ou 1.3 e a validação normal do certificado. Desvio para HTTP é recusado.
- Usa o proxy configurado no Windows.
- As URLs, os tamanhos, o arquivo `.part` e a conferência SHA-256 são os mesmos.
- Cada falha diz a causa. Nada incompleto fica no disco.

#### Revisão do pacote

- **Proteções do Windows ligadas** nos três programas: Control Flow Guard, compatibilidade com pilha protegida (CET),
  bibliotecas só da pasta do sistema e soma de verificação do arquivo.
- **Pastas do PC de compilação saíram** dos três programas. Antes, eles guardavam o caminho do código-fonte e o usavam
  como segunda opção.
- **Fora do pacote: 193 arquivos da SDL3** que nenhuma compilação usa (scripts de manutenção, programas de teste e
  projetos de outros sistemas). O zip caiu de 8.557.709 para 8.096.335 bytes.

### 4. Problemas encontrados e correções

- **Mensagem enganosa:** um servidor que só aceita TLS antigo aparecia como "certificado recusado". O texto agora cita as
  duas causas.
- **O teste novo de identidade** reprovava o `Illbleed.exe` por guardar a pasta em que foi compilado. Isso vem das
  verificações internas da SDL3 e já era assim. O jogo é compilado no PC do jogador e não é distribuído; a exigência vale
  só para os três programas do pacote.

### 5. Testes executados

`ctest` completo: 101 de 101 em 596 s, sem teste pulado. Na primeira rodada, só o teste novo de identidade reprovou, pelo
motivo descrito na seção 4.

| Teste do pacote candidato | Resultado |
|---|---|
| Instalação limpa, compilador portátil baixado de verdade em pasta nova | passou (426 s, com outra instalação ao mesmo tempo) |
| Rede cortada antes do download (só para o instalador) | para em 16 s com erro claro; nada fica no disco |
| Rede cortada no meio do download | para em 32 s com erro claro; nada fica no disco |
| Arquivo real com SHA-256 errado | recusado e apagado |
| Certificado vencido, de outro nome, autoassinado e de autoridade desconhecida | os quatro recusados |
| Desvio do GitHub, erro 404, arquivo maior que o publicado e cancelar no meio | como esperado |
| 0.15.1 pública → candidata, pela linha de comando | 87 de 87 arquivos do jogador iguais byte a byte |
| 0.14.6 pública → candidata, pela janela | 87 de 87 iguais |
| Janela do Recompiler | abre normal, com o ícone novo |

O teste de identidade reprova os três programas públicos da 0.15.1, como deve.

#### VirusTotal

Resultados de 28/12/2026. O total muda porque nem todo antivírus responde em toda análise.

| Arquivo | 0.15.1 pública | 0.15.2 candidata |
|---|---|---|
| Zip | [4 de 67](https://www.virustotal.com/gui/file/60fca326715d4af22924af774669303218bc6f29521dc33073bb636dd935db32): Bkav, DeepInstinct, Google, Ikarus | [1 de 68](https://www.virustotal.com/gui/file/c79481ede42d00f22e75e5412d1eba65be973d2202b9e5d40ae2be638329d861): Kaspersky |
| `Illbleed-Recompiler.exe` | [3 de 70](https://www.virustotal.com/gui/file/9f30a2078f60b93688fc64684b4563df7396560282dea8404fc6abb1ece948e6): Bkav, CrowdStrike (60%), SecureAge | [1 de 68](https://www.virustotal.com/gui/file/ecc76592ceaccaed08f406a9ce1cbcb125bc3d925a72b7dc96bcc56378c869ef): Kaspersky |
| `ib-builder.exe` | [1 de 70](https://www.virustotal.com/gui/file/12cf787dbeffaad19eb529a93749870ac35ccaa0962b72a8027fe596141e428c): Bkav | [0 de 70](https://www.virustotal.com/gui/file/f7fe9f6806c306a20c8aea7eaef3b73971c6fc23de40e71dc5b52f8e572c24e0) |
| `ib-recomp.exe` | [a análise falhou](https://www.virustotal.com/gui/file/c2523dae45599c4f3fabed725a434961d6596e714696e6e04c87619b8e315f92) | [0 de 67](https://www.virustotal.com/gui/file/6d557f08da9209f60e9e6e284f71f68c998a17791ffc9594e18ddf4a52d829aa) |
| `chdman.exe` | [0 de 70](https://www.virustotal.com/gui/file/8a74468e3b0879698835b57c3b58e88e5a51e4de73bee6ef755c28530b5b040f) | o mesmo arquivo, não reenviado |

- **De 4 para 1 no zip,** dentro do limite de 3 da loja. Os quatro que marcavam a 0.15.1 responderam e não marcam mais.
- **A marcação que resta é nova:** `VHO:Trojan-PSW.Win32.Agent.gen`, um nome genérico da Kaspersky. Vem do
  `Illbleed-Recompiler.exe`; os outros dois programas passam limpos nela. A 0.15.1 não tinha essa marcação.
- **Uma análise incompleta:** no primeiro exame do zip, 17 antivírus não responderam a tempo e o resultado foi 0 de 49.
  O mesmo arquivo foi reanalisado uma vez, e o quadro usa o segundo exame. No `ib-recomp.exe`, o Google não respondeu a tempo.
- Foram enviados só os quatro arquivos, uma vez cada. Nenhuma variante foi feita para tentar passar.
- O Defender deste PC não achou nada na candidata.

### 6. Riscos e limitações

- **Sem assinatura digital,** o Windows ainda pode dizer "editor desconhecido", e marcações podem ir e voltar.
- **O resultado do VirusTotal vale para aquele arquivo naquele momento.** Recompilar para publicar muda o SHA-256.
- Não verificado: download por um proxy de verdade, PC sem Visual Studio, Windows 10 e a tela da própria Recomp Store.

### 7. Dados privados não versionados

Instalações, arquivos de jogador de teste, pacotes e registros ficam em `tmp/r152/`. Ao VirusTotal foram só o zip
candidato e os três programas, conferidos antes: sem dados pessoais, caminhos do PC, saves ou conteúdo do jogo.

### 8. Critérios de saída

- [x] Os programas dizem nome, versão e autor.
- [x] Download atual, com certificado, SHA-256 e erros claros.
- [x] Instalação limpa e atualizações preservam os arquivos do jogador.
- [x] No máximo 3 marcações no zip candidato (1 de 68).
- [ ] Revisão do PR e publicação.

### 9. Próximos passos

Revisão do PR. Depois da publicação, conferir de novo no VirusTotal o arquivo publicado. Assinar os programas é o que
reduz esse problema de forma duradoura, e depende do dono.
