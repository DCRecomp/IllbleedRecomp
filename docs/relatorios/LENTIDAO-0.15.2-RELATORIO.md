# Lentidão na 0.15.2: medições, correções e registro

**Situação: PR para revisão, sem versão nova.** Base: `main` em `6848a2c` (0.15.2). Medições de 28/12/2026, num PC só:
Ryzen 7 9700X, RTX 5080 (driver 32.0.16.2147), monitor 1920x1080 de 75 Hz, Windows 11. Os programas do dono ficaram
abertos, e a carga deles foi anotada em cada medição.

### 1. Objetivo e escopo

Um jogador disse que a 0.15.2 está lenta, sem enviar gravação, cena ou edição. Esta etapa mede o jogo, corrige só o que
as medições provaram e faz o jogo contar, na tela e no log, o que faltou neste relato. Velocidade, som, saves e
replays continuam iguais. Ficam fora: 60 imagens por segundo (IB17.6), versão nova e resposta ao jogador.

### 2. Arquivos alterados

- `native/play_log.*` (novos), `app/illbleed_main.cpp`, `app/bug_recorder.*`, `native/diagnostic_recording.*`: log, avisos,
  gravação F5 e o ritmo da exibição (`DisplayPace`).
- `native/vk_loader.*`, `native/vulkan_backend.*`, `native/vulkan_present.*`: motivo de cada falha, modo de exibição, vezes
  que a janela foi refeita e tempo de espera.
- `system/machine/hybrid_machine.*`, `system/firmware/boot_firmware.hpp`: salto exato da espera do jogo.
- `system/pvr/pvr_render.cpp`: desenho por software mais rápido, com os mesmos pixels.
- Testes: `tests/unit/play_log.cpp`, `software_picture.cpp` e `vulkan_refusing.cpp` (novos), `vulkan_missing.cpp`,
  `diagnostic_recording.cpp`, `tests/integration/ib15_rate.cpp`, `ib_dev_scenes.cpp` e os dois `CMakeLists.txt`.
- `README.md`: o que enviar quando o jogo está lento.

### 3. Evidências e decisões

Os quadros mostram o **trabalho por campo** em milissegundos: média / 99% dos campos ficam abaixo. O limite é 16,7 ms (o
jogo tem 60 campos por segundo). "Seg. lentos" são os segundos que não chegaram a 60 campos. Uma medição de cada vez.

#### A. A janela segurava o jogo inteiro (causa provada)

O jogo esperava o monitor ou o driver a cada campo. Se um deles entrega menos de 60 imagens por segundo, tudo ficava lento
na mesma proporção, som incluído, mesmo num PC rápido. Prova na janela real, com uma `vulkan-1.dll` de teste que atrasa a
entrega das imagens:

| Campos por segundo, depois da abertura | 0.14.6 | 0.15.2 | Com a correção |
|---|---|---|---|
| Sem limite (o normal) | 60,0 | 60,0 | 60,0 |
| 30 imagens por segundo (33,3 ms), na entrega | **30,0; o som falhou 204 vezes** | **30,0; o som falhou 200 vezes** | 59,9 a 60,1; o som falhou 1 vez |
| 30 imagens por segundo, na espera da imagem livre | não medido | **30,0; o som falhou 201 vezes** | 60,0; o som falhou 1 vez |
| 59 imagens por segundo (16,9 ms) | não medido | 59,2; o som falhou 6 vezes | 60,0; o som falhou 3 vezes |

Situações reais que podem dar esse limite: VSync num monitor abaixo de 60 Hz, ou um limite de quadros no driver ou em
outro programa. **Não se sabe se é o caso do jogador.**
O defeito não é novo: a 0.14.6 faz o mesmo. Sozinho, ele não explica um jogo que ficou lento só ao atualizar.

Correção (`DisplayPace`): quando o jogo está atrasado **e** a última espera pelo monitor passou de 3 ms, ele segue sem
mostrar uma imagem, no máximo 3 seguidas. O jogo roda todos os campos; só a exibição pula. Num PC lento por outro motivo,
nada é pulado.

#### B. Desenho por software

É o que o jogo usa quando o Vulkan não abre. Até a 0.15.2 isso era silencioso. Edição original em 1x:

| Cena (900 campos) | Vulkan 0.14.6 | Vulkan 0.15.2 | Software 0.14.6 | Software 0.15.2 | Remasterizada, software 0.15.2 |
|---|---|---|---|---|---|
| Jogo novo | 4,2 / 6,1 | 4,6 / 7,3 | 15,3 / 26,8 (3 seg. lentos) | 13,4 / 19,9 | 17,2 / 25,5 (10 seg. lentos) |
| Fase 3 | 3,9 | 4,7 | 14,3 | 11,9 | 15,9 (3 seg. lentos) |
| Casa HB03A | 3,2 / 5,1 | 4,6 / 9,0 | 4,5 | 5,7 | 6,6 |
| HS08A | 3,8 / 5,4 | 4,2 / 8,7 | 4,0 | 4,6 | 5,6 |

Este é um processador forte: num mais fraco, o desenho por software não chega à velocidade normal. Não foi medido em outro PC.

Correção: o mesmo desenho, com as contas repetidas feitas uma vez só e o trabalho dividido melhor entre os núcleos. Antes e
depois, medidos em pares, 900 campos:

| Cena, software | Antes | Depois |
|---|---|---|
| Jogo novo, original | 11,6 / 16,3 (8 campos atrasados) | **8,4 / 12,5** (1) |
| Jogo novo, remasterizada | 14,4 / 19,7 (92) | **10,6 / 16,2** (6) |
| HB03A, original | 4,7 | **3,3** |
| Jogo novo, original, com o PC 47% ocupado (2 repetições) | 15,2 / 24,5 (217) | **9,7 / 16,0** (9) |

#### C. Cenas de 30 imagens por segundo gastavam mais na 0.15

Em HB03A e HS08A o próprio jogo faz 30 imagens por segundo, também na 0.14.6, e passa metade do tempo num laço que só lê um
aviso na memória. Desde a 0.15.0 cada bloco vale 10 ciclos em vez de 20, então esse laço dá o dobro de voltas: 3,2 ms viraram
4,6 ms em HB03A. Longe do limite neste PC, mas pesa num processador mais fraco.

Correção: as voltas que não podem ver nada novo são contadas no relógio sem rodar. HB03A: 4,1 / 8,8 → **2,9 / 6,0**, abaixo
da 0.14.6. Memória, processador, relógio e número de blocos iguais em cada um dos 48 segundos conferidos.

#### D. O que não mostrou lentidão neste PC

- **0.14.6 contra 0.15.2, Vulkan, 3 repetições (mediana):** nenhum segundo lento.

| Cena | 0.14.6 Visual Studio | 0.14.6 portátil | 0.15.2 Visual Studio | 0.15.2 portátil |
|---|---|---|---|---|
| Jogo novo | 5,0 | 4,2 | 5,4 | 4,8 |
| Fase 2 | 4,1 | 4,9 | 4,7 | 4,4 |
| Fase 3 | 5,0 | 3,7 | 4,9 | 4,3 |
| Fase 5 | 4,3 | 4,0 | 4,4 | 4,0 |
| HC00A | 4,2 | 4,4 | 4,4 | 4,0 |

  No pior segundo, a 0.14.6 mostra 49 imagens no jogo novo e 40 na fase 3; a 0.15.2 mostra 60 nas duas.
- **Compilador:** o do Visual Studio fica até 0,6 ms atrás do portátil. Não é causa.
- **Fora da rota do parque:** 14 cenas na 0.15.2, 1.200 campos cada, com Vulkan: média de 3,8 a 5,7 ms e nenhum segundo lento.
  Houve picos isolados: 208 ms em HS08A (na repetição, 10 ms; na remasterizada, um de 120 ms) e até 58 ms na abertura. A
  origem deles não foi achada.
- **Opções na 0.15.2, Vulkan, jogo novo:** 4x 5,3 / 8,3; remasterizada 5,0 / 8,1; remasterizada com tudo alto 7,5 / 11,0.
- **VSync ligado e desligado, na janela real:** 60,0 campos por segundo nos dois, com os dois compiladores.

#### E. O que o jogo conta agora

- **Na tela:** o aviso de desenho por software, com o motivo e o que fazer.
- **`logs\illbleed.log`:** versão, compilador, placa, desenho e exibição em uso, opções, Windows e, a cada 5 segundos,
  campos e imagens por segundo, falhas do som, divisão do tempo, vezes que a janela foi refeita e imagens puladas.
- **`logs\illbleed-anterior.log`:** o log da sessão anterior.
- **F5:** o relatório ganha as mesmas informações. Sem nome, conta ou caminho de pasta, e nada sai do PC.

### 4. Problemas encontrados e correções

- A primeira forma do salto da espera reprovou: 10 de 48 segundos iguais, porque saltava também dentro da volta que fecha um
  campo. Agora essa volta roda inteira, e os 48 são iguais.
- `vulkan_missing` era pulado em PC com o controle de conta (UAC) desligado. Agora usa um driver de teste que recusa tudo e
  sempre roda.
- O desenho com mipmaps dá um valor diferente no compilador portátil e no Visual Studio **já na 0.15.2**. O teste aceita os
  dois valores da 0.15.2, um para cada compilador.
- Já existia em `6848a2c`: o `ib-recomp.exe` não liga com o compilador portátil (falta `-municode`). Só afeta quem desenvolve;
  o pacote usa o programa pronto. Não corrigido aqui.

### 5. Testes executados

`ctest` completo com o compilador do Visual Studio: **105 de 105 em 415 s**, 8 ao mesmo tempo, sem repetição e sem teste
pulado. Depois dele só entraram três quebras de linha no fim de arquivos; o jogo foi compilado de novo e os testes de unidade
repetidos. Com o compilador portátil: os 4 testes de unidade do que mudou, e as medições acima.

| Teste | O que garante |
|---|---|
| `play_log` (novo) | textos do log, log anterior, aviso uma vez só; o ritmo antigo cai à metade com tela a 30 e o novo não; a 75 Hz ou em PC lento nada é pulado |
| `software_picture` (novo) | 8 desenhos com o mesmo resultado do código da 0.15.2, pixel por pixel |
| `ib15_flag_wait` (novo) | 48 segundos da rota iguais com e sem o salto da espera |
| `vulkan_missing` | sem driver que funcione, o jogo diz o motivo e usa o software |
| `diagnostic_recording` | os campos novos da gravação |

Fora do `ctest`: os atalhos da névoa e do arredondamento de cor deram zero diferenças em todos os números possíveis, nos dois
compiladores. O aviso na tela foi conferido na imagem da janela, com o driver recusado e sem Vulkan nenhum.

### 6. Riscos e limitações

- **A causa do jogador continua desconhecida.** O item A dá exatamente "jogo todo lento em PC bom", mas isso não prova que é o
  caso dele.
- O limite de imagens foi simulado por uma DLL. Nenhum monitor abaixo de 60 Hz nem limite de driver real foi testado.
- Só um PC, com processador forte. Placas AMD e Intel, notebooks e Windows 10 não foram testados.
- Não verificados, por leitura do código: a janela pode ser refeita sem parar se o driver sempre disser "não ideal", e uma
  falha de exibição passa o jogo para o GDI até fechar. O log agora mostra os dois.
- Com a tela limitada a 30, o jogo mostra menos imagens, mas anda na velocidade certa.
- Revisão pelo Codex **não feita**: o modelo padrão não é aceito nesta conta e, com outro modelo, o limite de uso acabou
  (volta em 29/12/2026 às 8h). O código foi relido por quem o fez.

### 7. Dados privados não versionados

Medições, programas e a cópia de teste do jogo ficam em `tmp/r153/`. Nenhum arquivo, save ou gravação do dono foi tocado.

### 8. Critérios de saída

- [x] Medições na mesma cena, uma troca por vez.
- [x] Correções só do que foi medido, com estado final igual.
- [x] Aviso, log, log anterior e F5.
- [x] Testes automáticos e `ctest` completo.
- [ ] Revisão do PR.

### 9. Próximos passos

Revisão do PR. A recomendação é publicar como 0.15.3: o defeito A deixa o jogo na metade da velocidade em PC bom, e o log novo
responde às perguntas que faltaram neste relato. Depois, pedir ao jogador os dois arquivos da pasta `logs`.
