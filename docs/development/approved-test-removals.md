# Testes e asserts removidos com ordem do dono

`scripts/checks/test_guard.py` falha quando some um teste ou cai a contagem de asserts de um arquivo de teste. Cada
item abaixo cita o teste (com o nome antigo, numa linha so: a ferramenta procura o texto inteiro) ou o arquivo, a
data, a versao e o motivo.

- 2026-12-14, 1.5.3, zig_imgui/src/gridtools.zig: o teste mudou de nome junto com a largura da lista de tabelas (260
  para 262 px, decisao do dono de 13/12); o corpo continua. Nome antigo:
  `table list width: Table and Rows whole with the thin bar (no sideways bar), never under 260 nor over 40% of the window`
