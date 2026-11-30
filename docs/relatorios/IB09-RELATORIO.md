# IB09 — Tempo, eventos e tarefas

**Resultado: concluída em 29/11/2026.** As tarefas de dispositivo do boot híbrido rodam pela fila
nativa sobre o tempo emulado, ordenadas por prazo e, no empate, por inserção. Execuções repetidas
do mesmo roteiro produzem a mesma sequência de eventos nos mesmos ciclos e terminam com a mesma
memória.

## Mudanças

- `ib::native::BasicEventQueue<Time>` (`native/include/ib/event_queue.hpp`) passou a ser genérica
  no tipo de tempo. `EventQueue` continua sendo a versão com `steady_clock` para tarefas do host.
  `next()` e `size()` foram acrescentados.
- `BootBus` agenda a conclusão do Maple e o fim de render em `BasicEventQueue<uint64_t>`, com
  ciclos da CPU. Antes, os eventos vencidos no mesmo passo rodavam na ordem de inserção, mesmo
  quando um prazo anterior tinha sido agendado depois. Agora rodam por prazo.
- Traço de eventos (`BootBus::trace`) registra o ciclo e os bits de interrupção do Holly que
  subiram. Isso cobre DMA de canal 2 e G2, Maple, fim de render, vblank, fim das listas do TA e
  YUV.

## Evidência

`us_event_order` roda duas vezes, da entrada até o campo 1.600, com pulsos de Start a cada 150
leituras do controle. A execução passa por aviso, título, menu, introdução e carregamento do
parque.

| Medida | Resultado |
|---|---|
| Eventos registrados | 8.193 |
| Bits de interrupção vistos | `0x893DF`: fim de render (3 bits), vblank de entrada e saída, YUV, fim das listas opaca, modificadora e translúcida, Maple, AICA DMA e canal 2 |
| Ordem no tempo | não decrescente |
| Traços das duas execuções | idênticos (8.193/8.193) |
| RAM e VRAM finais | iguais nas duas execuções |

`native_events` agora também cobre um evento agendado depois com prazo anterior, que roda primeiro,
e o empate por ordem de inserção. As capturas do roteiro da IB06 ficaram inalteradas.

## Limitações

- A transferência do GD-ROM continua no relógio próprio do modelo de firmware, avançado com os
  mesmos ciclos. Os timers da TMU e da AICA são contadores avançados a cada passo, não eventos.
- As tarefas internas do jogo não foram mapeadas: a ordem validada é a dos eventos de hardware que
  as acordam.
- O relógio emulado avança 20 ciclos por bloco (IB05). A ordem é determinística, mas o tempo
  absoluto difere do console.
