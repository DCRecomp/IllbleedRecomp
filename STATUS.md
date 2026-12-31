# STATUS — Illbleed Recompiled

Atualizado em 2026-12-27. Este arquivo é a fonte autoritativa do checkpoint. Cada fato registra o que foi verificado,
como e quando.

## Estado das etapas

| Etapa | Estado | Evidência/relatório |
|---|---|---|
| IB00 | CONCLUIDA | build limpo e smoke aprovados; `docs/relatorios/IB00-RELATORIO.md` |
| IB01 | CONCLUIDA | identidade e entrada verificadas em `docs/relatorios/IB01-RELATORIO.md` |
| IB02 | CONCLUIDA | seis entradas comparadas arquivo a arquivo em `docs/relatorios/IB02-RELATORIO.md` |
| IB03 | CONCLUIDA | comparação independente do decodificador e semântica sintética aprovadas em docs/relatorios/IB03-RELATORIO.md |
| IB04 | CONCLUIDA | Imagem completa da edição USA compilada e vinculada. [Relatório da IB04](docs/relatorios/IB04-RELATORIO.md) |
| IB05 | CONCLUIDA | Boot híbrido até o primeiro quadro desenhado. Sequência de configuração e quadros conferidos com o Flycast dentro das tolerâncias documentadas. [Relatório da IB05](docs/relatorios/IB05-RELATORIO.md) |
| IB06 | CONCLUIDA | Roteiro de entrada até o parque, com controle verificado. Builder instala a partir do CHD. [Relatório da IB06](docs/relatorios/IB06-RELATORIO.md) |
| IB07 | CONCLUIDA | Interfaces tipadas em `runtime/`, adaptadores do legado, medidores e comparador de disco (0 divergências em 10.806 setores). [Relatório da IB07](docs/relatorios/IB07-RELATORIO.md) |
| IB08 | CONCLUIDA | Provedor nativo de disco por arquivos: 504.450 setores iguais ao GDI. Arquivo ausente e leitura parcial falham de forma explícita. Instalação usa os arquivos. [Relatório da IB08](docs/relatorios/IB08-RELATORIO.md) |
| IB09 | CONCLUIDA | Tarefas de dispositivo pela fila nativa no tempo emulado. Duas execuções: 8.193 eventos idênticos e memória final igual. [Relatório da IB09](docs/relatorios/IB09-RELATORIO.md) |
| IB10 | CONCLUIDA | Teclado e controles SDL3 com ligações remapeáveis, zona morta radial e reconexão testada com controle virtual. [Relatório da IB10](docs/relatorios/IB10-RELATORIO.md) |
| IB11 | CONCLUIDA | Cartão de memória na porta A; saves versionados com CRC e backup; recuperação após falha de escrita, integridade e migração testadas. [Relatório da IB11](docs/relatorios/IB11-RELATORIO.md) |
| IB12 | CONCLUIDA | Reprodutor nativo de SFD (MPEG-1 + ADX): 239 quadros acima de 35 dB e áudio idêntico ao ffmpeg; sincronia, término, interrupção e proporção testados. [Relatório da IB12](docs/relatorios/IB12-RELATORIO.md) |
| IB13 | CONCLUIDA | Lista de comandos de render executada por software e Vulkan (129 quadros, pior 34,1 dB); roteiro em Vulkan passa contra o Flycast; recuo para software testado. [Relatório da IB13](docs/relatorios/IB13-RELATORIO.md) |
| IB14 | CONCLUIDA | 64 vozes do AICA (PCM, ADPCM, envelope, filtro, loop, pan) com saída SDL3; testes sintéticos de início, fim, níveis, mixagem, loops e relógio; no roteiro, níveis a 0,2 dB do Flycast e intervalos entre notas com erro mediano de 11 amostras. [Relatório da IB14](docs/relatorios/IB14-RELATORIO.md) |
| IB14 (produto) | CONCLUIDA | Pedido de 29/11: render em paralelo e cache de texturas (Vulkan 22,1 → 8,6 ms por campo; 1061 → 24 campos acima de 16,7 ms), janela pelo Vulkan, Vulkan sem SDK, compilador portátil (Zig) conferido de ponta a ponta, opções e manifesto da Recomp Store (0 erros no esquema), tela do Recompiler e menu de configurações no jogo. Pacote 0.14.2 (`0.<etapa>.<correção>`): montado do commit 3aa02a9, 7.793.518 bytes, SHA-256 `bb66bc259bfef7f0255f9d5a57911bedf8ac2bc225b406818a7f9076a97aab17`; ctest 55/55; ponta a ponta pelo zip com os argumentos do perfil: código 0, imagem e som, jogo abre. Pacote 0.14.3 (som na velocidade certa, resolução interna 1x–4x): commit b6cbbc2, 7.797.562 bytes, SHA-256 `4d5f1df90725d34289e012ec3352f1fb13d6194ad82d253a8292e707f7c38d7e`; ctest 56/56; ponta a ponta pelo zip: código 0, imagem e som, jogo abre. Correção 0.14.4 (imagem e som travando em processadores mais lentos): na parte jogável, 14,2 → 5,3 ms por campo na média de três rodadas alternadas, com imagem, som e memória idênticos à 0.14.3; ctest 57/57. Pacote 0.14.4: commit 1adfff1, 8.152.843 bytes, SHA-256 `5e30ba70ed4f6c41e3b82c929039949397bb6bb75072396200172091ee230624`; ponta a ponta pelo zip com o compilador portátil: código 0, imagem e som, jogo abre até o menu principal. Versão 0.14.5: gravação de diagnóstico com F5 no jogo ([relatório](docs/relatorios/IB14-GRAVACAO-F5.md)), ctest 58/58. Pacote 0.14.5: commit 88ea408, 8.172.010 bytes, SHA-256 `f46c405b5d1a00fce1c992457e51490d50530ea101e3828503a05900b5350c84`; ponta a ponta pelo zip: jogo instala e abre. Versão 0.14.6: menu de configurações ampliado ([relatório](docs/relatorios/IB14-MENU-CONFIGURACOES.md)), ctest 59/59. Pacote 0.14.6: commit 1d9002b, 8.180.589 bytes, SHA-256 `0e866c9be4b9de89c0460e1cbe205ad14b602a9058f45e21f43c1fcf0dd0395a`; ponta a ponta pelo zip: jogo instala e abre; publicado como pré-lançamento v0.14.6. [Relatório](docs/relatorios/IB14-PRODUTO-RELATORIO.md) |
| IB15 | CONCLUIDA (com ressalvas) | Confirmada pelo mantenedor (repassado em 24/12/2026). Critérios e subetapas no [plano até a partida](docs/planos/PLANO-ATE-A-PARTIDA.md). IB15.1 feita: referências do roteiro com relógio fixo (40 linhas, a cada 60 campos) e testes `ib15_references_repeat` e `ib15_references`. IB15.2 feita: o início do disco, as rotinas copiadas para a RAM e o driver de som são C++ gerado na instalação; as referências saem iguais com zero instrução interpretada. IB15.3 feita: os interpretadores saíram do `Illbleed.exe`; código não compilado vira erro com o endereço (falta confirmar na campanha inteira). IB15.4 feita: o tempo por eventos dá o mesmo jogo que atualizar os aparelhos a cada bloco (teste `ib15_events_every_block`). IB15.5 feita: 19 funções do kit da SEGA em C++ e os outros acessos a aparelhos por 20 serviços com nome; referências iguais com e sem cada grupo. Ressalva: a tabela de acessos vem do roteiro; um acesso novo na campanha é atendido e registrado, e a IB16.7 cobra a lista vazia. IB15.5b feita: cada bloco custa 10 ciclos em vez de 20 e o laço de espera do jogo gasta menos processador; a rota do parque fica em 60 imagens por segundo de jogo fora das pausas de carga (teste `ib15_park_rate`, com o custo antigo como caso negativo). Ressalvas: só essa rota do parque foi medida e o Dreamcast real não foi comparado. IB15.6 feita: o pacote 0.15.0 instala com o Visual Studio e com o compilador portátil; a flash e um cartão de memória no formato da 0.14.6 abrem na 0.15.0; andando no parque, o trabalho por quadro caiu de 4,5 para 2,8 ms em média. Ressalvas do fechamento: nenhum save feito pelo próprio jogo existe ainda para testar (IB16.3); em uma de oito medidas houve uma parada de 0,43 s esperando o desenho, que não se repetiu e não foi explicada (dono: IB16); só a campanha inteira confirma que não falta código compilado nem serviço. Em 27/12/2026, dois saves feitos pelo jogo dentro da 0.14.6 apareceram na 0.15.0, e um foi carregado e jogado; a primeira ressalva está fechada. Próxima: IB16.0. A pendência P1 foi resolvida pelo mantenedor em 24/12/2026. [Relatório da IB15](docs/relatorios/IB15-RELATORIO.md) |
| IB16 | EM ANDAMENTO | IB16.0 feita: `--gravar` guarda a sessão e `--reproduzir` a joga de novo sem janela, campo a campo. Três repetições iguais; entrada, hora, save ou estado trocados de propósito são acusados no campo certo. IB16.1 feita: `--campanha` abre o monitor, que liga as sessões pelo save, se recupera de uma queda e confere cada sessão sozinho; `--verificar-campanha` faz a conferência sem janela. IB16.2 feita: a conferência lista o que a campanha viu do jogo (arquivos, cenas, funções e serviços) e o que nunca foi visto; o fim do jogo exige dois sinais na mesma sessão, a cena dos créditos na memória e a música dela lida do disco, e só então a campanha pode ser aprovada; `--assistir` mostra uma gravação com imagem e som. Ressalva: nos testes a cena dos créditos foi pedida pela memória, porque nenhuma rota joga até o fim; o caminho real é da IB16.6. IB16.3 feita: uma campanha curta feita pelo agente (jogo novo, save pelo próprio jogo, continuar, salvar, derrubar o jogo e a janela, retomar) foi reproduzida igual no teste e no jogo instalado, sem tocar nos saves normais; uma busca no programa do disco achou os acessos a aparelhos das telas que nenhuma gravação abria. Uma sessão de uma hora de jogo, com botões sorteados, também foi reproduzida igual pelo jogo instalado. Ressalva: fases, combates e chefes não foram jogados. IB16.4 feita: a instalação traz o guia da partida em português e um atalho para a janela da campanha; os passos foram seguidos no jogo instalado, com a rota do piloto no lugar das mãos. Correções no caminho: a resolução interna de 2x a 4x não chegava à tela na parte 3D, e transparências do chão cobriam a barra de vida nas fases. Próximas: IB17 a IB19, e depois o pacote da partida (IB16.5). [Relatório da IB16](docs/relatorios/IB16-RELATORIO.md) |
| IB17 | EM ANDAMENTO | IB17.0 feita: a instalação e as configurações têm a edição Original ou Remastered; uma instalação antiga vale como Original e trocar de edição mantém saves e configurações. IB17.1 feita: a edição é escolhida no instalador, na linha de comando e na Recomp Store; as quatro instalações de teste passaram, também em pasta com acento. IB17.2 feita: a tela OPTIONS do jogo ganha a linha PC SETTINGS, ligada na Remastered e opcional na Original; o jogo não percebe a linha. IB17.3 feita: 16:9 com mais cenário dos lados e o mostrador no meio, com o jogo igual campo a campo (e correção em `diagnostic_recording.cpp` para reduzir capturas largas baixas sem encolher 854x480). Ressalva: das fases só foi vista a entrada, e chefes e cenas de história não foram vistos em 16:9. IB17.4 feita: suavização de bordas (MSAA 2x–8x), filtro anisotrópico (2x–16x), sombra de contato e níveis de qualidade (Original, Leve, Média, Alta, Personalizada); 26/26 checagens GPU passaram depois da correção de borda em telas 2D (`contact.frag`). Em 29/12 a sombra de contato ficou mais leve: na placa integrada, a entrada do parque em `2x`, `4x`, `16x` com sombra foi de 32 para 60 campos por segundo; a Alta em `3x` foi de 19 para 25 a 29. Ressalvas: PC fraco ainda não medido (IB17.9) e fases avançadas/chefes não inspecionados. IB17.5 feita: pacotes de texturas HD reconhecidos pelo conteúdo. Sem pacote, o custo é zero e a imagem é igual à da base `6df1c83` (`lines=40 differing=0`). Com pacote, cada textura é identificada e preparada uma vez, em segundo plano, com no máximo 1 GiB: com um pacote sintético 4x, o quadro caiu de 35,1 para 5,5 ms em média na RTX 5080, e ficou em 5,5 ms na placa integrada da mesma máquina. Ressalvas: nenhum pacote de jogador foi testado, só a rota do parque foi medida, e um PC fraco inteiro fica para a IB17.9. Referência da IB15 atualizada para a base `6df1c83` (a antiga ficou em `tmp/rel156/refs-cceaf23.txt`). IB17.6 feita: 60 imagens por segundo também onde o jogo desenha 30 (título, menu, uma casa com combate e cenas de história, medidos), com opção no menu, ligada na Remastered e desligada na Original. Desligada, a imagem e o jogo são iguais aos da 0.15.3 (3.141 imagens comparadas); ligada, jogo, som, saves e gravações não mudam e o controle não atrasa. Se o PC não acompanha, a opção entra em pausa sozinha e o jogo segue na velocidade certa. Ficam abaixo de 60 os cortes de câmera e as imagens paradas. Ressalvas: placa integrada, PC fraco de verdade, chefes e as outras casas não foram medidos. [Relatório da IB17](docs/relatorios/IB17-RELATORIO.md) |
| Versão 0.15.0 | PUBLICADA como pré-lançamento em 28/12/2026 | Tag `v0.15.0` em `f53ab82`. Pacote da `main` em `967304d` com a correção do ponteiro nulo do jogo. Fora do parque foram abertos, quase tudo pela memória, 6 fases, 87 lugares, 37 de 39 telas, 127 de 129 cenas de história, 5 combates e um chefe, sem instrução interpretada. As 5.021 rotinas conhecidas têm código compilado; 3.156 (63%) foram executadas de fato. Atualizar da 0.14.6 mantém saves e configurações, mas apaga `bugs/` e `mods/` (corrigido na 0.15.1). Falta a campanha inteira. [Relatório da 0.15.0](docs/relatorios/VERSAO-0.15.0-RELATORIO.md) |
| Versão 0.15.1 | PUBLICADA como pré-lançamento em 28/12/2026 | Tag `v0.15.1` em `c5ec296`. Retida na Recomp Store por 4 marcações de antivírus (tratadas na 0.15.2). Recompilar ou trocar de edição mantém `mods`, `bugs` e `logs`, movidos sem segunda cópia, e o jogo anterior volta sozinho se a troca falhar. A 0.15.0 e a 0.14.6 públicas foram atualizadas com os 169 itens do jogador iguais byte a byte; falha forçada na troca, disco cheio e arquivo preso deixaram o jogo anterior inteiro. O jogo em si não mudou. [Relatório da 0.15.1](docs/relatorios/VERSAO-0.15.1-RELATORIO.md) |
| Versão 0.15.2 | PUBLICADA como pré-lançamento em 28/12/2026 | Tag `v0.15.2` em `171359b`. Trata os alarmes falsos de antivírus: os programas agora dizem nome, versão e autor, e o compilador portátil é baixado por WinHTTP, com certificado, SHA-256 e erros claros. No VirusTotal, o zip tem 1 marcação de 68 (a 0.15.1 tinha 4 de 67). Atualizar da 0.15.1 e da 0.14.6 públicas manteve os 87 arquivos de teste do jogador. O jogo em si não mudou. Os programas continuam sem assinatura digital. [Relatório da 0.15.2](docs/relatorios/VERSAO-0.15.2-RELATORIO.md) |
| Lentidão na 0.15.2 | CORRIGIDA no PR 29 (28/12/2026) | Relato de um jogador, sem gravação. Com Vulkan, nada ficou lento no PC de teste, com as duas versões e os dois compiladores. Provado e corrigido: um limite de imagens do monitor ou do driver deixava o jogo inteiro na mesma proporção (30 imagens por segundo = metade da velocidade), também na 0.14.6. O desenho por software e as cenas de 30 imagens por segundo ficaram mais leves, com o mesmo resultado. O jogo avisa quando desenha por software, e o log diz onde o tempo foi. A causa do jogador não foi confirmada. [Relatório](docs/relatorios/LENTIDAO-0.15.2-RELATORIO.md) |
| Versão 0.15.3 | PUBLICADA como pré-lançamento em 28/12/2026 | Tag `v0.15.3` em `2867739`. O jogo não anda mais devagar quando o monitor ou o driver limita as imagens; desenho por software mais leve; aviso e log para quem está com o jogo lento. No commit do pacote, o `ctest` passou 105 de 105. A instalação limpa e a atualização da 0.15.2 pública passaram com o compilador portátil, com os 90 arquivos de teste do jogador iguais. No VirusTotal, o zip tem 0 marcação de 67. A causa do relato de lentidão não foi confirmada. [Relatório da 0.15.3](docs/relatorios/VERSAO-0.15.3-RELATORIO.md) |
| Versão no menu principal | ACEITA no PR 33 (28/12/2026), vai na 0.15.4 | O menu principal do disco mostra a versão do jogo, por cima da imagem, nas duas edições. Avisa quando o Builder ao lado é mais novo que o jogo e, fora do RecompLauncher, quando há versão nova no GitHub (dá para desligar). O jogo fica igual campo a campo com e sem a leitura que acha o menu. Ressalva: não foi visto no ROG Ally nem numa atualização de verdade pelo launcher. [Relatório](docs/relatorios/VERSAO-NO-MENU-RELATORIO.md) |
| Versão 0.15.4 | PUBLICADA como pré-lançamento em 28/12/2026 | Leva ao jogador os 60 quadros por segundo (IB17.6, PR 32) e a versão no menu principal (PR 33). Tag `v0.15.4` em `d8ff46a`. A instalação nova e a atualização da 0.15.3 pública passaram com o compilador portátil, com os 89 itens de teste do jogador iguais, e o menu mostra a versão nas duas. No VirusTotal, o zip tem 0 marcação de 65. A janela do Recompiler e o RecompLauncher não foram testados neste pacote. [Relatório da 0.15.4](docs/relatorios/VERSAO-0.15.4-RELATORIO.md) |
| Versão 0.15.5 | PUBLICADA como pré-lançamento em 29/12/2026 | Leva ao jogador a sombra de contato mais leve (IB17.4, item 10, PR 35). Tag `v0.15.5` em `e24929c`. A instalação nova e a atualização da 0.15.4 pública passaram com o compilador portátil, com os 89 itens de teste do jogador iguais, e a sombra liga e desliga pelo menu nas duas. No VirusTotal, o zip tem 0 marcação de 66. O ganho não foi medido de novo neste pacote, e a janela do Recompiler, o RecompLauncher e o ROG Ally não foram testados nele. [Relatório da 0.15.5](docs/relatorios/VERSAO-0.15.5-RELATORIO.md) |
| Versão 0.17.0 | PRÉ-LANÇAMENTO | Builder Windows x64 com o pacote da L3, 8.144.676 bytes, SHA-256 `482af24be145617b316de8d1ea50b75311c1260230e1f32132e3e2e5a2541579`. Tag `v0.17.0` em `7bdd313`. [Relatório da 0.17.0](docs/relatorios/VERSAO-0.17.0-RELATORIO.md) |
| IB17-L (idiomas) | EM ANDAMENTO | L0 a L2 integradas. A L3 oferece 551 entradas em PT-BR, com tradução por IA aguardando revisão de falante nativo e cobertura visual dirigida. Textos em imagens ficam para a L4. [Relatório da L3](docs/relatorios/IB17-L3-PTBR.md). |
| IB18–IB20 | PENDENTE | Critérios, ordem e dependências no [plano até a partida](docs/planos/PLANO-ATE-A-PARTIDA.md). A partida gravada da IB16 é a única parte que só o mantenedor pode fazer. O requisito de 24/12/2026 (60 imagens diferentes por segundo nas duas edições) foi atendido na IB17.6, com as exceções do relatório. |

## Conversão integral em 28/11/2026

O gerador produziu 86 arquivos C++ privados, incluindo o despachante. A compilação cobre
as 695.154 posições da imagem estática. A reprodução de cinco capturas comparou RAM e
registradores. A regressão passou em 34 de 34 testes. Só os trajetos exercitados têm
equivalência dinâmica verificada. Os quatro achados da revisão foram aceitos e corrigidos:
seleção independente de testes, despacho de trap, parada interna no bloco e publicação
completa da saída.

## Primeira fatia jogável em 29/11/2026

Um roteiro indexado pelas leituras do controle leva o C++ recompilado do aviso inicial até o
parque. Lá, o personagem anda e o menu de status abre. As quatro capturas ficam entre 25,5 e
30,5 dB contra o Flycast. Os quadros feitos depois de andar estão 8 dB mais perto da própria
referência do que da captura anterior. O jogo agora parte só do disco: a entrada sintetizada é
igual à captura (RAM, registradores e PVR), exceto o relógio. O `Illbleed-Recompiler.exe`
instalou o jogo a partir do CHD, e o executável instalado chegou ao primeiro quadro. Com os
dados privados, os 40 testes Release passaram.

## Primeiro quadro em 29/11/2026

O C++ gerado executou a edição USA da entrada até a tela de aviso de cartão de memória. Os
provedores legados de hardware ficam em `legacy/` (`ib_legacy_boot`): barramento com DMA, Maple,
TA e rasterizador de software do PVR, ARM7 e AICA para o driver de som e chamadas de firmware.
O teste `us_first_frame` confirmou 358 escritas de configuração idênticas antes do primeiro
render. Também confirmou o mesmo total de bytes de comandos de som. Nos dois quadros, nenhum
canal diferiu em mais de 8, um passo do RGB555. O teste falhou nas duas mutações aplicadas, uma
num pixel e outra numa escrita de registrador. As rotinas de interrupção copiadas para a RAM
rodaram no interpretador da IB03: 29.532 instruções em 23 endereços. A AICA não sintetiza som.
O tempo nativo avança por bloco, por isso o primeiro quadro saiu no campo 151, contra 181 na
referência. Com os dados privados, os 37 testes Release passaram. Numa árvore limpa, passaram 23.
O novo teste sintético `legacy_devices` está entre eles.

## Inicialização após o temporizador

O novo teste opcional da IB05 compara 59 campos e 16 MiB de RAM. A sequência de
acessos ao temporizador usa a sonda nativa. A revisão em `reviews/ib05-timer.md`
registrou esse limite e motivou a verificação explícita da seleção no CTest.
Os 35 testes Release passaram.

## Fatos já verificados

- 2026-11-24: estrutura de pastas e documentos da raiz criados no padrão DCRecomp; repositório Git iniciado no branch
  `main`, sem commits.
- 2026-11-24: CMake mínimo configurado, compilado e com o teste smoke aprovado (ver o relatório da IB00).
- 2026-11-26: `ib-sh4-aot` traduz `mov.b/w/l` em todos os modos sem GBR e `mova`, com `--base` para o PC e
  `--output`. O teste `sh4_aot_memory` traduz um programa sintético, compila o resultado e confere os 16
  registradores e 64 KiB de memória contra o executor; uma extensão de sinal quebrada de propósito fez o teste falhar.
  Recusa explícita: carga pós-incremento com Rn = Rm (manual e executor divergem), instrução relativa ao PC em
  delay slot e modos GBR. Build Release limpo com os cinco testes aprovados.
- 2026-11-26: estimativa de cobertura de `1ST_READ.BIN` (descida recursiva a partir da entrada e dos prólogos
  `sts.l pr,@-r15`; 57,2% do arquivo alcançado): 70,9% das instruções alcançadas são traduzíveis, contra 38,3% antes
  do acesso à memória. Maior lacuna: grupo `Fxxx` (FPU), seguido de `4xxx`.
- 2026-11-26: semântica da FPU movida do executor para `translator/sh4/include/sh4/fpu_ops.hpp`, usada pelo executor
  e pelo C++ gerado. O código gerado recebe `Sh4State` e `Sh4Bus`. O AOT traduz todas as instruções da FPU e
  `lds`/`sts` (também `.l`) de MACH, MACL, PR, FPUL e FPSCR; PR, SZ, FR, DN e RM são lidos em tempo de execução.
  O teste `sh4_aot_fpu` (77 instruções sintéticas, precisão simples e dupla, pares, troca de bancos, fipr/ftrv/fsca,
  FPU em delay slot) compara todo o estado da CPU e 64 KiB de memória.
- 2026-11-26: corrigido bug herdado da IB03: no MSVC Release o FPSCR.RM era ignorado (3 / -5,25 arredondado ao mais
  próximo com RM=01, padrão do reset e do SDK). Causa: aritmética fora da janela de `fesetround` sem
  `fenv_access`. Correção: `#pragma fenv_access(on)` no cabeçalho e `-frounding-math` no GCC. Novo teste
  `testFpuRounding` em `sh4_semantics`; sem a correção, ele e o `sh4_aot_fpu` falham. Seis testes aprovados no Release.
- 2026-11-26: a estimativa chegou a 88,0% antes da implementação das chamadas e dos retornos.
- 2026-11-26: o C++ gerado passou a traduzir `bsr`, `jsr`, `bsrf`, `rts`, `rte`, `jmp` e `braf`.
  O teste `sh4_aot_calls` verifica chamadas a código compilado separadamente, retorno e salto final. Detectou
  um PC desatualizado ao despachar e ao observar `pref`. O gerador agora publica o endereço de destino no
  despacho e o endereço da instrução nas funções de callback.
- 2026-11-26: adicionados modos de memória via GBR, SGR/DBR e operações inteiras de comparação, rotação,
  deslocamento variável e divisão em etapas. O teste `sh4_aot_alu` cobre também `rte`, que restaura o
  estado antes da instrução seguinte, e laços com `bf` e `bf/s`. O executor interpretava deslocamentos
  negativos dos desvios condicionais como positivos. O teste falhou antes da correção e passou depois.
- 2026-11-26: cargas `mov.b/w/l @Rm+,Rn` com Rm = Rn agora preservam o valor carregado no registrador.
  O teste `sh4_aot_memory` confere os três tamanhos. A revisão independente em `reviews/ib04-sh4-aot.md`
  apontou que o executor aceitava instruções proibidas no delay slot e perdia o slot de `bt/s` e `bf/s`
  não tomados. Corrigidos os dois pontos com a mesma regra no executor e no tradutor para desvios, `trapa`,
  escritas em SR e formas relativas ao PC, conforme o [manual SH-4 da Renesas](https://www.renesas.com/en/document/mas/sh-4-software-manual?language=en)
  (seções 5 e 9.56). Os casos negativos falharam antes da correção. Os oito testes passaram no build Release
  em `tmp/ib04-checkpoint-release`.
- 2026-11-26: a leitura estática de `1ST_READ.BIN` encontrou 397.745 palavras de instrução em 695.154
  palavras do arquivo (57,2%). Todas as instruções encontradas passaram na sondagem isolada e as 35.779
  posições de delay slot passaram na sondagem em contexto sintético. A análise ainda deixa 13.088
  chamadas e 747 saltos indiretos sem destino confirmado. As 5.062 entradas candidatas são estimativas,
  sem verificação de fronteiras de função ou de execução do jogo.
- 2026-11-24: `git check-ignore` recusa `ISO/`, `game-data/`, `generated/`, `analysis/`, `tmp/` e imagens de disco.
- 2026-11-26: `ib-sh4-aot --base HEX --entry HEX --input ARQUIVO` recebe palavras SH-4 de 16 bits em formato
  little-endian. A descoberta começa no endereço indicado, segue os dois caminhos dos desvios condicionais e
  encontra destinos locais de `bsr`. O gerador ignora palavras fora do fluxo, preserva as instruções dos delay
  slots e resolve durante a execução as transferências por registrador para qualquer instrução local já alcançada
  no fluxo normal.
  Os demais destinos indiretos são entregues ao ambiente de execução. A entrada original em hexadecimal continua
  disponível. Sem `--entry`, o tradutor mantém a leitura linear.
- 2026-11-26: `sh4_aot_flow` compila e executa um programa sintético com dados intercalados, duas formas de
  chamada local, desvios condicionais tomados e não tomados e um salto local sem empilhar uma chamada C++.
  O teste compara registradores e memória com o executor. `sh4_aot_flow_cli` compara as duas formas de entrada e
  verifica a rejeição de argumentos, instruções e limites inválidos sem criar saída parcial. Os dez testes
  passaram no build Release criado em `tmp/ib04-flow-release`.
- 2026-11-26: a revisão em `reviews/ib04-flow.md` identificou que o roteamento indireto descartava blocos locais
  já alcançados por uma aresta comum. O teste passou a chamar um endereço interno sem entrada própria de `bsr`.
  A chamada foi parar no ambiente externo antes da correção e executou localmente depois. A saída existente é
  preservada de propósito quando a tradução falha e o processo sinaliza o erro. O teste da CLI confirma tanto
  a preservação do arquivo anterior quanto a ausência de arquivo parcial.
- 2026-11-26: o analisador encontra destinos de `jsr`, `bsrf`, `jmp` e `braf` quando consegue calcular o
  registrador do desvio no próprio bloco. Ele segue destinos novos até esgotar as descobertas e usa o valor
  anterior ao delay slot. A opção `--readonly-literals` permite usar os dados da entrada como constantes em
  cargas relativas ao PC e em cargas indexadas quando o endereço é calculável. Use a opção quando esses dados
  estiverem no mesmo endereço em execução e seus valores puderem ser tratados como imutáveis.
- 2026-11-26: `sh4_aot_indirect` executa C++20 gerado para uma chamada e um salto encadeados que só são
  encontrados por constantes na imagem sintética. Compara registradores e memória com o executor da IB03.
  A validação da CLI cobre a opção para literais, um desvio relativo para trás, uma entrada indexada e
  a interrupção da propagação em um ponto de junção.
- A revisão independente em `reviews/ib04-indirect.md` identificou um salto indireto para o meio de um
  bloco já alcançado. O achado foi aceito e corrigido. O tradutor agora divide o bloco e reavalia
  os destinos antes de traduzir mais instruções. O teste reproduziu a falha no código anterior e
  passou com a correção nas duas disposições dos blocos em memória.
- Os 11 testes passaram no Windows x64 após recompilar em Release em `tmp/ib04-indirect-release/`.
- 2026-11-26: `ib-sh4-aot --standalone` gera um `main` para programas SH-4. O ambiente usa os bytes da
  entrada como memória somente leitura e acrescenta 64 KiB para a pilha e os dados. O executável sintético
  retornou `R0=42` após uma chamada de função, uma leitura de constante e a restauração da pilha.
  O teste confirma falhas para salto sem código traduzido, escrita na imagem e `TRAPA` sem tratador.
- A revisão independente em `reviews/ib04-sh4-standalone.md` registrou três achados, todos aceitos.
  O ambiente rejeita instruções que dependem de tratadores ausentes, o `main` usa o nome qualificado da
  função e os fluxos de saída verificam erros após descarregar seus buffers. O caso `--name image`
  falhou na compilação anterior e passou com a correção. A simulação de disco cheio com `/dev/full`
  fica disponível em sistemas que oferecem esse dispositivo e ficou fora da execução no Windows.
- Os 12 testes passaram no build Release limpo de Windows x64 em `tmp/ib04-standalone-verified/`.
- `--indirect-target` permite fornecer vários destinos conhecidos de chamadas e saltos indiretos.
  Cada endereço informado começa um bloco e `--entry` continua sendo o ponto inicial. A CLI rejeita
  endereços ímpares, fora da imagem ou que apontem para instrução ilegal. O executável sintético
  resolveu uma chamada e um salto encadeados lendo os endereços em tempo de execução. Os 12 testes
  passaram no Windows x64 em Release em `tmp/ib04-indirect-target-release/`.
- A revisão em `reviews/ib04-indirect-target.md` motivou testes para um destino abaixo de `--entry` e
  outro na última palavra da imagem. A previsão de `R0=15` foi descartada. O retorno da função deixa
  `R0=9` e a sequência final soma 3. O teste diferencial e a execução autônoma confirmaram 12.
- A opção `--indirect-table` inclui destinos de uma tabela de ponteiros absolutos de 32 bits cujo
  endereço e tamanho são informados na CLI. O programa sintético leu o índice da memória, saltou
  pelo segundo ponteiro e retornou `R0=43`. Os 12 testes passaram no Release limpo em
  `tmp/ib04-indirect-table-release/`.
- A revisão em `reviews/ib04-indirect-table.md` não identificou falhas no código. A sugestão de
  cobertura adicional foi aplicada com uma entrada binária, ponteiro com a metade alta preenchida
  e tabela encaixada exatamente no fim da imagem.
- `--indirect-table-rel16` aceita tabelas de deslocamentos de 16 bits com sinal em relação à base
  informada. O programa sintético leu o índice da memória e chegou a um destino anterior à tabela.
  Os 12 testes passaram em Windows x64 Release, em `tmp/ib04-relative-table-release/`.
- A revisão em `reviews/ib04-relative-table.md` não encontrou defeitos. O teste adicional combina
  os formatos absoluto e relativo na mesma invocação.
- `--report-flow` lista em stderr os endereços das chamadas e saltos indiretos alcançados e os
  destinos que a análise conseguiu inferir. O teste distingue destinos locais, externos, desalinhados
  e dinâmicos e confirma que o C++ gerado sai separado. Os 12 testes passaram em Release no Windows
  x64 em `tmp/ib04-flow-report-release/`.
- A revisão em `reviews/ib04-flow-report.md` motivou um teste para a combinação com `--output` e
  revelou uma falha na reavaliação de destinos inferidos.
- 2026-11-27: a análise agora refaz a alcançabilidade a partir das entradas explícitas ao descobrir
  uma junção que pode invalidar inferências. Erros ficam pendentes até a estabilização do grafo.
  A regressão cobriu duas ordens de exploração e destinos descartados com instruções válidas ou
  ilegais. Um destino ilegal que permanece alcançável ainda provoca erro. Os 12 testes passaram
  no build limpo Windows x64 Release em `tmp/ib04-flow-revalidation-release/`.
- A revisão em `reviews/ib04-flow-revalidation.md` mostrou que uma divisão de bloco introduzida
  por um caminho descartado ainda podia esconder um destino independente. O reinício agora
  refaz as divisões e reconsidera as junções cujo predecessor desapareceu. O teste confirma que
  o destino independente volta ao C++ e que sua variante ilegal volta a gerar diagnóstico.
  Se uma junção invalida a própria inferência que a revelou, o desvio permanece dinâmico.
- 2026-11-27: com `--readonly-literals`, o analisador resolve destinos lidos por `mov.w` e `mov.l`
  a partir de registradores de endereço conhecidos, incluindo deslocamento imediato e pós-incremento.
  Um executável sintético avançou o ponteiro, leu o segundo endereço e saltou para a função correta.
  Os testes cobrem extensão de sinal, origem e destino iguais e comportamento sem a opção.
  Os 12 testes passaram em Windows x64 Release.
- A revisão em `reviews/ib04-register-load.md` motivou testes com destinos diferentes para conferir
  a escala do deslocamento e com cargas longas desalinhadas ou truncadas.
- 2026-11-27: com `--readonly-literals`, a análise segue automaticamente tabelas cujo índice fica
  limitado por `and #máscara,r0` a até 16 valores. `--report-flow` lista esses possíveis destinos como
  `candidates`. A CLI confirmou os dois destinos da tabela sintética e o executável escolheu
  um deles a partir do índice lido da RAM. Os 12 testes passaram em Windows x64 Release.
- A revisão em `reviews/ib04-bounded-table.md` encontrou uma combinação impossível em `add r0,r0`.
  A análise agora usa o mesmo valor para os dois operandos quando eles são o mesmo registrador e
  evita combinar escolhas de dois conjuntos variáveis. A regressão reproduziu o erro antes da
  correção. Uma tabela de 32 entradas legíveis também verifica o limite de inferência.
- O analisador passou a aceitar máscaras em registradores no `and` quando um operando é conhecido.
  O teste usa 32 entradas legíveis para distinguir a máscara de 16 valores da de 32. Para
  `and Rn,Rn`, os valores possíveis são preservados. Os 12 testes passaram em Windows x64 Release.
- A revisão em `reviews/ib04-register-mask.md` motivou os testes de limite e de operandos iguais.
  O caso de dois registradores distintos com vários valores continua dinâmico. A análise atual
  não representa a relação entre os conjuntos, embora algumas combinações admitam inferências.

## Pendências

Na IB04, `--readonly-literals` também permite inferir destinos a partir de
leituras `MOV.B` na imagem, com extensão de sinal. O teste cobre o último
byte da imagem em endereço ímpar e confirma que o destino permanece dinâmico
sem a opção. A regressão falhou antes da mudança e os 28 testes passaram em Release.

Na IB04, a análise de destinos passou a acompanhar `SWAP.B`, `SWAP.W` e
`XTRCT`. Quatro programas sintéticos verificam endereços montados com bytes
e palavras de 16 bits, incluindo a reutilização do mesmo registrador. A
regressão falhou antes da alteração e os 28 testes Release passaram depois.

Na IB04, a análise de destinos agora acompanha deslocamentos de contagem
variável com `SHAD` e `SHLD` quando a contagem ou o operando é constante,
ou quando os dois operandos usam o mesmo registrador. Cinco casos sintéticos
cobrem contagens positivas, negativas e o limite de 32 bits. A regressão
falhou antes da alteração e a suíte Release passou nos 28 testes.

Na IB04, a análise genérica preserva os candidatos de salto após extensão de
byte e palavra com ou sem sinal e após rotação de bits. Seis sequências sintéticas
verificam a classificação do endereço, incluindo um destino desalinhado. A
regressão falhou antes da mudança e a suíte Release passou nos 28 testes.

Na IB04, a análise de destinos agora acompanha os deslocamentos lógicos à direita
de 1, 2, 8 e 16 bits e os deslocamentos aritméticos de 1 bit. O teste cobre a
preservação do sinal em `SHAR` e a propagação em `SHAL`. A regressão falhou
antes da alteração e os 28 testes passaram depois em Release.

Na IB04, a análise de destinos também propaga `SUB`, `NEG` e `NOT`. A subtração
de um registrador dele mesmo produz zero mesmo com valor inicial desconhecido.
Quatro casos sintéticos verificam o endereço final do salto. O teste falhou antes
da alteração, e os 28 testes Release passaram depois.

Na IB04, a análise de destinos agora propaga valores por `OR` e `XOR` com
operando imediato ou registrador constante. Ela também reconhece `XOR` de
um registrador com ele mesmo como zero. Dois conjuntos variáveis em registradores
distintos continuam sem inferência. O teste de destinos falhou antes da mudança
e os 28 testes Release passaram depois.

Na preparação da IB14, o mixer PCM mono combina vozes pelo número absoluto da
amostra. O teste cobre entrada e saída de uma voz, volume, repetição, saturação e
equivalência entre um bloco inteiro e dois blocos menores. Os 28 testes passaram
em Release. A saída para um dispositivo de áudio e a comparação com o jogo seguem pendentes.
Concluídas na IB14, em 29/11/2026: o jogo toca pelas vozes do AICA no SDL3, e o roteiro foi
comparado com o Flycast. Veja o relatório da IB14.

Na preparação da IB15, o componente de instalação `Standalone` do CMake instalou
somente `ib-standalone.exe` com `BUILD_TESTS=OFF`. O executável instalado produziu
`R0=43` com a entrada sintética. Os projetos vinculados ao executável incluem o
ambiente AOT e o estado SH-4, com o executor de referência ausente. A aprovação da
IB15 ainda exige verificar o produto jogável e a regressão completa do roteiro.
Na conferência da IB15, os 28 testes registrados no CTest passaram em Release.
A busca na árvore local e nos alvos CMake confirmou a ausência de um executável
jogável de Illbleed. A verificação V3 de campanha e pacote do jogo continua pendente.

Na preparação da IB13, o renderizador por software executa comandos de limpeza
e preenchimento de retângulos em um quadro RGBA8. O teste compara cada pixel após
recorte e sobreposição e confere que dimensões inválidas preservam o destino.
A IB13 também executa esses comandos no backend Vulkan fora da janela. Habilite-o
com `-DIB_ENABLE_VULKAN=ON`. O teste Vulkan estrito comparou os pixels e a
preservação do fundo com a saída por software. A validação de sincronização passou
e a suíte Release passou nos 26 testes. O build sem Vulkan também passou no
teste de fallback. A tentativa de simular ausência de driver no build com Vulkan
não isolou o driver, então esse cenário fica sem confirmação.

A revisão `reviews/ib13-vulkan.md` motivou a publicação de handles só após sucesso,
a espera adicional em caso de falta de memória e o caso de dimensões inválidas.
O teste não injeta falhas de alocação. Uma medição de quadro 3×2 ficou abaixo de
1 µs em software e perto de 93 ms no Vulkan, incluindo a criação do dispositivo.
O Vulkan agora reutiliza o dispositivo por thread. O registro de chamadas
confirmou uma criação e uma destruição do dispositivo para três submissões.
Uma medição sem o registro de chamadas ficou em cerca de 0,3 ms com o dispositivo
já criado. O buffer e o pool de comandos ainda são alocados por quadro.

O executável `ib-render-preview` apresenta um quadro sintético numa janela Win32.
O teste abre uma janela oculta e confere três cores do mesmo quadro numa superfície
GDI em memória. Os 27 testes Release passaram, e o teste de janela também passou
no build sem Vulkan. A revisão `reviews/ib13-device-window.md` levou ao redesenho
completo no redimensionamento e ao tratamento de recorte vazio. Ela também apontou
que faltas persistentes de memória na espera podem atrasar indefinidamente o recuo
e que uma falha de quadro recria o dispositivo. Esses cenários ficaram sem correção
e sem reprodução. A validação com quadros do jogo continua pendente.

Na preparação da IB12, a linha do tempo de vídeo seleciona o quadro mais recente
cujo horário já chegou no relógio do áudio. O teste cobre a espera pelo primeiro
quadro, a seleção entre quadros e horários repetidos. A suíte Release passou nos
24 testes. A decodificação, a apresentação, a proporção da imagem, a interrupção e
o término da reprodução seguem pendentes.

Na preparação da IB11, o gravador nativo escreve em um diretório temporário ao
lado do save e publica o arquivo somente após fechar a gravação. O teste bloqueia
uma atualização, relê o save anterior e confirma que uma nova tentativa funciona.
A suíte Release passou nos 23 testes. O formato do jogo, a verificação de integridade,
a migração e a recuperação após queda de energia seguem pendentes. Um diretório de
gravação deixado por encerramento abrupto bloqueia a próxima atualização.

Na preparação da IB10, a normalização do eixo analógico zera a entrada na zona
morta e reescala o curso restante até os extremos. O teste cobre ambos os sentidos,
os limites da zona morta e os extremos do eixo. A suíte Release passou nos 22 testes.
A integração SDL3, as ações de teclado, o remapeamento e a reconexão seguem pendentes.

Na preparação da IB09, a fila nativa ordena eventos por prazo e preserva a ordem
de inserção entre prazos iguais. O chamador fornece a hora monotônica, o que permite
repetir a sequência sem depender do relógio real. O teste repetiu a mesma sequência
e a suíte Release passou nos 21 testes. A integração com as tarefas do jogo e a
comparação com o provedor legado seguem pendentes.

Na preparação da IB08, o leitor nativo aceita um deslocamento em bytes e informa quantos
bytes foram lidos. O teste verifica os bytes exatos, a leitura parcial, o fim de arquivo, o
arquivo ausente e a rejeição de um diretório. A suíte Release passou nos 20 testes.
A integração com o adaptador do jogo e a equivalência com o provedor legado seguem pendentes.

Na preparação da IB07, `executeStandalone` expõe o resultado da execução ao ambiente
nativo sem usar o console. O ponto de entrada gerado mantém a mesma saída e os mesmos
diagnósticos pelo adaptador já existente. Os 19 testes Release passaram e o Builder
conferiu o resultado 43 com o binário sintético. A comparação entre provedores da IB07
segue pendente.

Como preparação da IB06, o alvo opcional `ib-standalone` no CMake lê um binário SH-4,
gera C++20 e compila o executável. Configure `IB_STANDALONE_INPUT` com o caminho do
programa e, quando necessário, `IB_STANDALONE_BASE` e `IB_STANDALONE_ENTRY` com
endereços hexadecimais sem prefixo. Um programa sintético retornou 42 no build limpo
e 43 após mudar a entrada e recompilar. A área jogável da IB06 segue pendente.

O teste sintético `sh4_aot_frame` traduz um laço SH-4 para C++20 que grava quatro pixels
em RAM. A saída coincide byte a byte com o executor de referência e com a imagem 2×2 esperada.
A suíte Release passou nos 19 testes.

O tradutor genérico agora resolve destinos que dependem de um `AND` entre dois registradores
com conjuntos conhecidos e sem bits em comum. Nesse caso, o resultado é sempre zero. Quando os
bits se sobrepõem, o desvio permanece dinâmico. O caso sintético falhou antes da mudança e a
suíte Release passou nos 18 testes depois dela.

Em 27/11/2026, o primeiro bloco real de Illbleed USA V1.002 foi recompilado para C++20 e executado
em Windows x64 Release. Partindo de `0xAC010000`, o teste reproduziu a leitura de zero e a escrita
de `0x800` no registrador de controle de cache, com um único despacho para `0x8C0D0B80`.
Os 16 registradores gerais, o PC e os registradores de controle conferidos concordaram com a captura
do Flycast. A captura local está em `tmp/ib04-us-entry/states.json`. O teste fornece o valor de leitura
observado e verifica a escrita, sem simular os efeitos do cache.

Para reproduzir com a extração local da IB02:

```powershell
cmake --preset vs -B tmp/ib04-us-entry/build -DIB_US_BOOT_IMAGE:FILEPATH=C:/Source/recomp-illbleed/tmp/ib02-native-chd/files/1ST_READ.BIN
cmake --build tmp/ib04-us-entry/build --config Release --parallel
ctest --test-dir tmp/ib04-us-entry/build -C Release --output-on-failure
```

Passaram os 13 testes. Uma cópia alterada foi rejeitada pelo SHA-256 e o teste nativo detectou
um destino de salto adulterado ao ser exercitado diretamente. Os três achados da revisão
`reviews/ib04-us-entry.md` foram aceitos: contar os despachos, separar saídas por configuração e
aceitar caminhos Unicode, também verificados na geração e execução. O próximo trecho a validar
começa em `0x8C0D0B80`. O primeiro quadro continua pendente.

O teste seguinte encadeou a entrada e o C++ gerado para `0x8C0D0B80`. A execução chegou a
`0x8C0D23AA` com os mesmos 59 campos de registradores do depurador e os mesmos 16 MiB de RAM
de uma captura independente do Flycast. Entre a entrada e esse ponto mudaram 13.311 bytes.
Para reproduzir, acrescente `-DIB_US_BOOT_CAPTURE:PATH=C:/Source/recomp-illbleed/tmp/ib04-cache-run`
à configuração acima. A captura local foi produzida por `tmp/ib04-cache-run/fullregs.py`.
Cada par de arquivos `start` e `stop` contém a RAM inteira e os 59 campos do pacote GDB
em palavras little-endian. Os 14 testes passaram em Release. Alterações isoladas em cópias
da RAM final e de um registrador do banco inativo fizeram o teste falhar.

A revisão `reviews/ib04-us-cached.md` levou à comparação dos bancos inteiros e dos registradores
de ponto flutuante expostos, além do cálculo incremental do SHA-256. O depurador não forneceu
o banco XF. O teste verifica as operações observadas no CCR, sem validar o estado interno do cache.
A rotina em `0x8C0D23AA` retornou em C++ a `0x8C0D0B9E` com os mesmos 59 campos
do depurador e 16 MiB de RAM do Flycast. Houve 87 bytes diferentes entre entrada e retorno
na captura dessa rotina. A geração inclui o destino indireto `0x8C0922A0`.
Um segundo teste executou desde `0xAC010000` até esse retorno usando uma única captura
pareada. Isso evita combinar estados de sessões distintas, que apresentaram diferenças na RAM.
Para os testes adicionais, habilite `IB_US_ROUTINE_CAPTURE` e `IB_US_CHAIN_CAPTURE`
com os caminhos absolutos de `tmp/ib04-routine` e `tmp/ib04-chain`. Cada captura tem o
script local de reprodução. A revisão `reviews/ib04-us-routine.md` encontrou dois problemas
de seleção de testes no CMake, ambos corrigidos. As duas configurações isoladas passaram
em 14 testes cada e a combinada passou nos 16 em Release. O próximo trecho começa no retorno.

O C++ continuou após `0x8C0D0B9E`, entrou em `0x8C02E10C` e executou a chamada
de `0x8C02E394` para `0x8C067C08`, incluindo o retorno a `0x8C02E398`.
Nos testes `us_boot_startup` e `us_boot_startup_return`, cada execução começa na
entrada original e termina com os mesmos 16 MiB de RAM e 59 campos de registradores do
Flycast. São capturas pareadas independentes em `tmp/ib04-startup` e
`tmp/ib04-startup-return`, usadas por `IB_US_STARTUP_CAPTURE` e
`IB_US_STARTUP_RETURN_CAPTURE`. A revisão `reviews/ib04-us-startup.md` levou à
verificação explícita do endereço de retorno no despacho. A suíte Release passou nos
18 testes. O salto indexado dentro de `0x8C067C08` não foi observado neste caminho.

- IB04: a inferência automática ainda depende de endereços calculáveis e índices com poucos
  valores possíveis. Faltam outros padrões de limite e endereços que dependem de dados de execução.
  Endereços e tabelas conhecidos
  podem ser informados com `--indirect-target`, `--indirect-table` e `--indirect-table-rel16`.
  O ambiente de execução continua recebendo endereços fora dos trechos descobertos.
  O teste sintético `legacy_devices` cobre os provedores do boot híbrido da IB05. A sequência real
  só é validada com os dados privados, em `us_first_frame`.
- IB05: o tempo do boot híbrido é aproximado por bloco. As rotinas de interrupção na RAM ainda são
  interpretadas. A AICA não gera áudio. O renderizador não desenha volumes modificadores nem fog
  de tabela. Detalhes em `docs/relatorios/IB05-RELATORIO.md`.
