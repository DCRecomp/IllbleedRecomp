# IB07 — Fundação do port nativo e fronteiras medidas

**Resultado: concluída em 29/11/2026.** O jogo agora fala com o host por interfaces tipadas, sem
endereços do jogo nem estado do SH-4. O hardware legado chega a elas por adaptadores. Cada
fronteira tem medidor, e o disco tem um comparador em sombra entre dois provedores.

## Três camadas

| Camada | Onde | Conteúdo |
|---|---|---|
| Interfaces | `runtime/include/ib/port/port.hpp` | `DiscSource`, `PadSource`, `FrameSink`, `Clock`, `NvStore` e `BoundaryStats` |
| Provedores genéricos | `runtime/include/ib/port/providers.hpp` (`ib_port`) | `MeteredDisc`, `ShadowDisc`, `MeteredPad`, `FunctionPad`, `MeteredFrames`, `HostClock`, `FixedClock` e `DirectoryStore` |
| Adaptadores do legado | `legacy/` | `GdiDisc`; GD-ROM HLE sobre `DiscSource`; Maple sobre `PadSource`; `HybridMachine::attachFrames`, que lê o framebuffer e entrega cada campo a um `FrameSink`; relógio por `Clock` |

**Isolamento.** O alvo `ib_port_isolation` compila os cabeçalhos da fronteira apenas com
`runtime/include`. Ele falha se esse caminho alcançar `sh4/` ou `legacy/`. As interfaces usam só
tipos da biblioteca padrão.

**Uso.**
- `Illbleed.exe`: teclado como `FunctionPad`, janela como `FrameSink` e flash em
  `DirectoryStore` (`save\`).
- Host do roteiro da IB06: medidores em todas as fronteiras e, com `--shadow-gdi`, o comparador
  de disco.

## Medição no roteiro da IB06 (2.119 campos)

| Fronteira | Chamadas | Unidades | Tempo de host |
|---|---|---|---|
| Disco | 10.806 | 10.806 setores | 55 ms |
| Controle | 2.050 leituras | 20 mudanças de estado | <1 ms |
| Quadros | 2.119 campos | 1.981 visíveis | 9 ms |
| Disco em sombra (IB02 × Builder) | 10.806 | 10.806 setores, 0 divergências | 32 ms |

Os dois provedores comparados são independentes: as faixas da IB02 e as faixas extraídas pelo
Builder a partir do CHD. As quatro capturas da IB06 ficaram iguais às anteriores à refatoração.

## Testes

- `port_boundaries` (sintético) cobre:
  - contagem do medidor de disco, inclusive as falhas;
  - comparador em sombra com provedores iguais e com um setor alterado de propósito (o setor 104
    é reportado e os bytes do primário são devolvidos);
  - mudanças de estado do controle e campos visíveis;
  - relógios e `DirectoryStore`: ausência, ida e volta e substituição;
  - `GdiDisc` sobre um disco sintético: dados Mode 1, leitura parcial no fim da faixa e faixa de
    áudio.
- `us_input_route` passa a usar `--shadow-gdi` quando `IB_US_SHADOW_GDI` está configurado, e
  falha com qualquer divergência.
- Com os dados privados, os 40 testes Release passaram. O longo `builder_install` não foi
  repetido nesta rodada.

## Limitações

- A AICA e o render ainda não têm fronteira própria. Eles entram na IB14 (`AudioSink`) e na
  IB13 (lista de comandos de render).
- Os adaptadores ainda leem os argumentos dos registradores de hardware, como o modelo de
  GD-ROM e o Maple. A elevação dos chamadores do jogo para as interfaces fica para depois.
