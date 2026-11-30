# IB02 — Extrator da edição USA

O primeiro caso de integração é a imagem CHD verificada na IB01. A entrada GDI equivalente pode ser criada em tmp/ com o extractcd do chdman para validar o leitor de faixas independentemente do caminho CHD.

A referência MIT do Blue Stinger contém leitura de CDI, setores, IP.BIN, ISO 9660 e SHA-256. A compilação inspecionada recusou CHD. Mapear cada formato ao leitor que realmente o suporta e registrar autoria antes de incorporar código.

1. Ler a geometria das faixas e o diretório ISO. Conferir o serial, a revisão e a identidade do executável com config/illbleed_us.toml. Testar a rejeição de entradas truncadas e hashes divergentes.
2. Produzir o manifesto com caminho, tamanho e hash de cada arquivo. Comparar os resultados sobre CHD e GDI. Validar o diretório de destino e publicar a extração somente após sucesso.
3. Exercitar CUE/BIN, CDI e os contêineres ZIP e 7z, incluindo arquivos auxiliares ausentes e caminhos que saiam da pasta de destino.
4. Integrar ib-extract ao CMake e executar a validação V2. Para o disco-alvo exigir 2.365 arquivos e o hash do executável verificado na IB01.
Primeiro teste executado: chdman extractcd gerou GDI com três faixas. O leitor de setores brutos de tmp/ib02_gdi_check.py confirmou a igualdade de caminhos e tamanhos para os 2.365 arquivos e o SHA-256 do boot frente à leitura CHD. Este é o caso de referência para testar ib-extract.
