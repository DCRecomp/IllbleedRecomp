# IB00 — Fundação

Em 25/11/2026, a configuração em diretório novo, a compilação Release e o teste smoke passaram no Windows x64.

```powershell
cmake --preset vs -B tmp/ib00-clean
cmake --build tmp/ib00-clean --config Release
ctest --test-dir tmp/ib00-clean -C Release --output-on-failure
git check-ignore -v ISO/a.chd game-data/a generated/a analysis/a tmp/a
```

CMake configurou e gerou o projeto com MSVC 19.50. O MSBuild produziu ib_smoke_tests.exe. CTest executou 1 teste, com 1 aprovação e 0 falhas. Os cinco caminhos privados foram reconhecidos pelo Git. O teste cobre a fundação C++, sem executar o jogo. Alterações de documentação em STATUS.md e neste relatório. A próxima etapa identifica o disco.
