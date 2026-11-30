# IB01 — Identificação do disco de Illbleed

Entrada localizada em 25/11/2026: `ISO/Illbleed (USA).chd`, 294.420.301 bytes. A região indicada pelo nome precisa de confirmação no cabeçalho do disco.

1. Fechar a IB00 com build limpo, teste mínimo e relatório de fundação.
2. Calcular o SHA-256 do CHD, verificar sua integridade e registrar a geometria das faixas. Manter a extração em diretório privado ignorado pelo Git.
3. Ler o IP.BIN e registrar produto, região, revisão, data e nome do executável. Identificar o executável de boot, seu tamanho, hash, embaralhamento, endereço de carga e ponto de entrada, indicando a evidência de cada conclusão.
4. Inventariar arquivos por tipo, identificar filmes, áudio e indícios do SDK. Comparar com Blue Stinger para delimitar o reaproveitamento do extrator na IB02.
5. Repetir a listagem e o hash do executável com um leitor independente. Investigar divergências antes de fixar a versão-alvo.
6. Registrar os metadados confirmados na configuração regional, nos manifestos e no relatório IB01. Rodar a validação V1 e atualizar STATUS.md. Detalhar IB02–IB20 com base nos resultados.
